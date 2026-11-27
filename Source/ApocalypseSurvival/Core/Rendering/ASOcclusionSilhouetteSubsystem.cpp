#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Characters/ASCharacterBase.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Rendering/ASOcclusionSilhouetteSettings.h"
#include "Core/Team/ASTeamTypes.h"
#include "Engine/Level.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GenericTeamAgentInterface.h"
#include "HAL/IConsoleManager.h"
#include "MapSystem/Vision/ASBuildingCutaway.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "MassRepresentationSubsystem.h"
#include "MassVisualizationComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"

namespace
{
	TAutoConsoleVariable<int32> CVarOcclusionSilhouette(
		TEXT("as.OcclusionSilhouette"),
		1,
		TEXT("Occluded character silhouette. 0: off, 1: on (default)."));

	// 이 태그가 붙은 컴포넌트는 실루엣 대상에서 뺀다 (판정 표시용 평면 메시 등).
	const FName NoSilhouetteTag(TEXT("NoSilhouette"));

	const FName AllyColorParameter(TEXT("AllyColor"));
	const FName EnemyColorParameter(TEXT("EnemyColor"));
	const FName OpacityParameter(TEXT("Opacity"));
	const FName DepthBiasParameter(TEXT("DepthBias"));
	const FName IndicatorStencilParameter(TEXT("OccludingStencilValues"));

	// r.CustomDepth 가 이 값이어야 스텐실까지 그려진다.
	constexpr int32 CustomDepthWithStencil = 3;

	bool MatchesBuildingPackage(const UObject& Asset, const TArray<FString>& Prefixes)
	{
		const FString PackageName = Asset.GetPackage()->GetName();
		return Prefixes.ContainsByPredicate([&PackageName](const FString& Prefix)
		{
			return !Prefix.IsEmpty() && PackageName.StartsWith(Prefix);
		});
	}

	void GatherBuildingMeshes(const AActor& Actor, const UASOcclusionSilhouetteSettings& Settings,
		bool bCutawayTarget, TArray<TWeakObjectPtr<UPrimitiveComponent>>& OutComponents)
	{
		if (Actor.IsA<APawn>() || Actor.IsA<AASMassMonsterSkeletalPresentationActor>())
		{
			return;
		}

		const FName BuildingTag = Settings.BuildingOccluderTag;
		const bool bWholeBuilding = bCutawayTarget || (!BuildingTag.IsNone() && Actor.ActorHasTag(BuildingTag))
			|| MatchesBuildingPackage(*Actor.GetClass(), Settings.BuildingActorPackagePrefixes);
		TInlineComponentArray<UStaticMeshComponent*> Meshes(&Actor, bWholeBuilding);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!IsValid(Mesh) || !Mesh->GetStaticMesh())
			{
				continue;
			}

			if (bWholeBuilding || (!BuildingTag.IsNone() && Mesh->ComponentHasTag(BuildingTag))
				|| MatchesBuildingPackage(*Mesh->GetStaticMesh(), Settings.BuildingMeshPackagePrefixes))
			{
				OutComponents.AddUnique(Mesh);
			}
		}
	}
}

void UASOcclusionSilhouetteSubsystem::SetIndicatorOcclusionParameters(UMaterialInstanceDynamic& Material)
{
	Material.SetVectorParameterValue(IndicatorStencilParameter,
		FLinearColor(static_cast<float>(AllyStencil), static_cast<float>(EnemyStencil), 0.0f, 0.0f));
}

void UASOcclusionSilhouetteSubsystem::ExcludeVisualEffect(UPrimitiveComponent& Component)
{
	Component.ComponentTags.AddUnique(NoSilhouetteTag);
}

bool UASOcclusionSilhouetteSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer) || IsRunningDedicatedServer())
	{
		return false;
	}

	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UASOcclusionSilhouetteSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	BuildingSpawnHandle = InWorld.AddOnActorSpawnedHandler(
		FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::QueueBuildingActor));
	BuildingDestroyHandle = InWorld.AddOnActorDestroyedHandler(
		FOnActorDestroyed::FDelegate::CreateUObject(this, &ThisClass::UnregisterBuildingActor));
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &ThisClass::HandleBuildingLevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &ThisClass::HandleBuildingLevelRemoved);
	for (ULevel* Level : InWorld.GetLevels())
	{
		HandleBuildingLevelAdded(Level, &InWorld);
	}
}

void UASOcclusionSilhouetteSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	if (UWorld* World = GetWorld())
	{
		if (BuildingSpawnHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(BuildingSpawnHandle);
			World->RemoveOnActorDestroyedHandler(BuildingDestroyHandle);
		}
		if (!World->bIsTearingDown)
		{
			ClearTargets();
		}
	}

	// 월드가 정리되는 중이다. 볼륨과 메시는 월드와 함께 사라지므로 여기서 액터를 직접 지우지 않는다.
	PostProcessVolume = nullptr;
	SilhouetteMaterial = nullptr;
	MarkedComponents.Reset();
	BuildingSources.Reset();
	PendingBuildingActors.Reset();
	BuildingOccluders.Reset();
	Super::Deinitialize();
}

void UASOcclusionSilhouetteSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const bool bShowSilhouettes = IsFeatureEnabled();
	if (!bShowSilhouettes && PostProcessVolume)
	{
		RemovePostProcess();
	}

	ScanTimer -= DeltaTime;
	if (ScanTimer > 0.0f)
	{
		return;
	}
	ScanTimer = FMath::Max(0.05f, GetDefault<UASOcclusionSilhouetteSettings>()->ScanInterval);

	RefreshTargets();
	if (bShowSilhouettes)
	{
		EnsurePostProcess();
	}
}

bool UASOcclusionSilhouetteSubsystem::IsFeatureEnabled() const
{
	return GetDefault<UASOcclusionSilhouetteSettings>()->bEnabled
		&& CVarOcclusionSilhouette.GetValueOnGameThread() != 0;
}

bool UASOcclusionSilhouetteSubsystem::EnsurePostProcess()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const UASOcclusionSilhouetteSettings* Settings = GetDefault<UASOcclusionSilhouetteSettings>();
	if (!SilhouetteMaterial)
	{
		UMaterialInterface* BaseMaterial = Settings->SilhouetteMaterial.LoadSynchronous();
		if (!BaseMaterial)
		{
			if (!bWarnedMissingMaterial)
			{
				bWarnedMissingMaterial = true;
				UE_LOG(LogApocalypseSurvival, Warning,
					TEXT("[OcclusionSilhouette] Silhouette material is not set or failed to load (%s). Silhouettes are off."),
					*Settings->SilhouetteMaterial.ToString());
			}
			return false;
		}
		SilhouetteMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (!SilhouetteMaterial)
		{
			return false;
		}
	}

	if (!bWarnedCustomDepth)
	{
		const IConsoleVariable* CustomDepth = IConsoleManager::Get().FindConsoleVariable(TEXT("r.CustomDepth"));
		if (CustomDepth && CustomDepth->GetInt() != CustomDepthWithStencil)
		{
			bWarnedCustomDepth = true;
			UE_LOG(LogApocalypseSurvival, Warning,
				TEXT("[OcclusionSilhouette] r.CustomDepth is %d. It must be %d (enabled with stencil) for team colours to work."),
				CustomDepth->GetInt(), CustomDepthWithStencil);
		}
	}

	// 프로젝트 설정에서 값을 바꾸면 다음 검사 때 바로 반영된다.
	SilhouetteMaterial->SetVectorParameterValue(AllyColorParameter, Settings->AllyColor);
	SilhouetteMaterial->SetVectorParameterValue(EnemyColorParameter, Settings->EnemyColor);
	SilhouetteMaterial->SetScalarParameterValue(OpacityParameter, Settings->Opacity);
	SilhouetteMaterial->SetScalarParameterValue(DepthBiasParameter, Settings->DepthBias);

	if (!PostProcessVolume)
	{
		// 이 머신의 화면에만 쓰는 볼륨이다. 복제하지 않고 저장하지도 않는다.
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		PostProcessVolume = World->SpawnActor<APostProcessVolume>(SpawnParams);
		if (!PostProcessVolume)
		{
			return false;
		}
		PostProcessVolume->SetReplicates(false);
		PostProcessVolume->bUnbound = true;
		PostProcessVolume->Settings.AddBlendable(SilhouetteMaterial, 1.0f);
	}
	return true;
}

void UASOcclusionSilhouetteSubsystem::RemovePostProcess()
{
	if (IsValid(PostProcessVolume))
	{
		PostProcessVolume->Destroy();
	}
	PostProcessVolume = nullptr;
}

void UASOcclusionSilhouetteSubsystem::RefreshTargets()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	TSet<TWeakObjectPtr<UPrimitiveComponent>> Seen;
	Seen.Reserve(MarkedComponents.Num());

	const uint8 LocalTeam = GetLocalTeamId();
	for (TActorIterator<AASCharacterBase> It(World); It; ++It)
	{
		AASCharacterBase* Character = *It;
		if (!IsValid(Character))
		{
			continue;
		}
		const FGenericTeamId Team = Character->GetGenericTeamId();
		if (Team == FGenericTeamId::NoTeam)
		{
			continue;
		}
		MarkActor(Character, Team.GetId() == LocalTeam ? AllyStencil : EnemyStencil, Seen);
	}

	for (TActorIterator<AASMassMonsterSkeletalPresentationActor> It(World); It; ++It)
	{
		MarkActor(*It, EnemyStencil, Seen);
	}

	// Mass 몬스터는 액터가 아니라 Visualizer 액터의 인스턴스 메시로 그려진다.
	if (const UMassRepresentationSubsystem* Representation = World->GetSubsystem<UMassRepresentationSubsystem>())
	{
		const UMassVisualizationComponent* Visualization = Representation->GetVisualizationComponent();
		if (const AActor* Visualizer = Visualization ? Visualization->GetOwner() : nullptr)
		{
			TInlineComponentArray<UInstancedStaticMeshComponent*> Instanced(Visualizer);
			for (UInstancedStaticMeshComponent* Component : Instanced)
			{
				MarkComponent(Component, EnemyStencil, Seen);
			}
		}
	}

	// 더는 대상이 아닌 메시(떼어 낸 무기 등)는 표시를 지운다.
	for (auto Marked = MarkedComponents.CreateIterator(); Marked; ++Marked)
	{
		if (!Seen.Contains(Marked.Key()))
		{
			RestoreComponent(Marked.Key().Get(), Marked.Value());
			Marked.RemoveCurrent();
		}
	}
}

void UASOcclusionSilhouetteSubsystem::MarkActor(AActor* Actor, const int32 StencilValue,
	TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutSeen)
{
	// 손에 든 무기는 따로 붙은 액터라서 같이 표시한다.
	TArray<AActor*> Actors;
	Actor->GetAttachedActors(Actors, true, true);
	Actors.Add(Actor);

	for (const AActor* Current : Actors)
	{
		if (!IsValid(Current))
		{
			continue;
		}
		// 체력바 위젯도 메시 컴포넌트라서, 몸과 무기에 쓰는 두 종류만 고른다.
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Current);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			if (Primitive && (Primitive->IsA<USkinnedMeshComponent>() || Primitive->IsA<UStaticMeshComponent>()))
			{
				MarkComponent(Primitive, StencilValue, OutSeen);
			}
		}
	}
}

void UASOcclusionSilhouetteSubsystem::MarkComponent(UPrimitiveComponent* Component, const int32 StencilValue,
	TSet<TWeakObjectPtr<UPrimitiveComponent>>& OutSeen)
{
	if (!IsValid(Component) || !Component->IsRegistered() || Component->ComponentHasTag(NoSilhouetteTag))
	{
		return;
	}

	FCustomDepthState* State = MarkedComponents.Find(Component);
	if (!State)
	{
		State = &MarkedComponents.Add(Component, FCustomDepthState{
			Component->CustomDepthStencilValue, Component->bRenderCustomDepth != 0, StencilValue});
	}
	State->AssignedStencil = StencilValue;

	// 두 함수 모두 값이 같으면 아무것도 하지 않으므로 매번 불러도 된다.
	Component->SetCustomDepthStencilValue(StencilValue);
	Component->SetRenderCustomDepth(true);
	OutSeen.Add(Component);
}

void UASOcclusionSilhouetteSubsystem::RestoreComponent(UPrimitiveComponent* Component, const FCustomDepthState& State)
{
	if (IsValid(Component) && Component->bRenderCustomDepth && Component->CustomDepthStencilValue == State.AssignedStencil)
	{
		Component->SetCustomDepthStencilValue(State.OriginalStencil);
		Component->SetRenderCustomDepth(State.bOriginallyEnabled);
	}
}

void UASOcclusionSilhouetteSubsystem::ClearTargets()
{
	for (const auto& Marked : MarkedComponents)
	{
		RestoreComponent(Marked.Key.Get(), Marked.Value);
	}
	MarkedComponents.Reset();
}

void UASOcclusionSilhouetteSubsystem::QueueBuildingActor(AActor* Actor)
{
	if (IsValid(Actor))
	{
		PendingBuildingActors.Add(Actor);
	}
}

void UASOcclusionSilhouetteSubsystem::RegisterBuildingActor(AActor* Actor)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
	{
		return;
	}

	const UASOcclusionSilhouetteSettings& Settings = *GetDefault<UASOcclusionSilhouetteSettings>();
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Components;
	GatherBuildingMeshes(*Actor, Settings, false, Components);
	if (const AASBuildingCutaway* Cutaway = Cast<AASBuildingCutaway>(Actor))
	{
		for (const AActor* Target : Cutaway->GetTargetActors())
		{
			if (IsValid(Target) && Target->GetWorld() == GetWorld())
			{
				GatherBuildingMeshes(*Target, Settings, true, Components);
			}
		}
	}

	if (Components.IsEmpty())
	{
		bBuildingOccludersDirty |= BuildingSources.Remove(Actor) > 0;
	}
	else
	{
		BuildingSources.Add(Actor, MoveTemp(Components));
		bBuildingOccludersDirty = true;
	}
}

void UASOcclusionSilhouetteSubsystem::UnregisterBuildingActor(AActor* Actor)
{
	PendingBuildingActors.Remove(Actor);
	bBuildingOccludersDirty |= BuildingSources.Remove(Actor) > 0;
}

void UASOcclusionSilhouetteSubsystem::HandleBuildingLevelAdded(ULevel* Level, UWorld* World)
{
	if (World == GetWorld() && Level)
	{
		for (AActor* Actor : Level->Actors)
		{
			RegisterBuildingActor(Actor);
		}
		bBuildingOccludersDirty = true;
	}
}

void UASOcclusionSilhouetteSubsystem::HandleBuildingLevelRemoved(ULevel* Level, UWorld* World)
{
	if (World != GetWorld())
	{
		return;
	}

	if (Level)
	{
		for (AActor* Actor : Level->Actors)
		{
			UnregisterBuildingActor(Actor);
		}
	}
	else
	{
		BuildingSources.Reset();
		PendingBuildingActors.Reset();
	}
	bBuildingOccludersDirty = true;
}

const TArray<TWeakObjectPtr<UPrimitiveComponent>>& UASOcclusionSilhouetteSubsystem::GetIndicatorBuildingOccluders()
{
	// Deferred actor construction can add the meshes after the spawn callback.
	for (auto Pending = PendingBuildingActors.CreateIterator(); Pending; ++Pending)
	{
		AActor* Actor = Pending->Get();
		if (!Actor || Actor->IsActorInitialized())
		{
			RegisterBuildingActor(Actor);
			Pending.RemoveCurrent();
		}
	}

	if (bBuildingOccludersDirty)
	{
		TSet<TWeakObjectPtr<UPrimitiveComponent>> Components;
		for (const auto& Source : BuildingSources)
		{
			if (!Source.Key.IsValid())
			{
				continue;
			}
			for (const TWeakObjectPtr<UPrimitiveComponent>& Entry : Source.Value)
			{
				if (const UPrimitiveComponent* Component = Entry.Get(); Component && Component->IsRegistered())
				{
					Components.Add(Entry);
				}
			}
		}
		BuildingOccluders = Components.Array();
		bBuildingOccludersDirty = false;
	}
	return BuildingOccluders;
}

uint8 UASOcclusionSilhouetteSubsystem::GetLocalTeamId() const
{
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			if (!Controller || !Controller->IsLocalController())
			{
				continue;
			}
			if (const IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(Controller->GetPawn()))
			{
				const FGenericTeamId Team = TeamAgent->GetGenericTeamId();
				if (Team != FGenericTeamId::NoTeam)
				{
					return Team.GetId();
				}
			}
		}
	}
	return ASTeam::PlayerTeamId;
}
