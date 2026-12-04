#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Camera/PlayerCameraManager.h"
#include "Characters/ASCharacterBase.h"
#include "Characters/Enemy/ASMonsterIndicatorGroundProjection.h"
#include "CollisionQueryParams.h"
#include "Components/BrushComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Components/ShapeComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/Rendering/ASOcclusionSilhouetteSettings.h"
#include "Core/Team/ASTeamTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/HitResult.h"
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
	const FName SilhouetteOpacityParameter(TEXT("Opacity"));
	const FName DepthBiasParameter(TEXT("DepthBias"));
	const FName FarGapParameter(TEXT("FarGap"));
	const FName SmallWidthParameter(TEXT("SmallWidth"));
	const FName SmallThicknessParameter(TEXT("SmallThickness"));
	const FName PixelRuleParameter(TEXT("PixelRule"));
	const FName IndicatorStencilParameter(TEXT("OccludingStencilValues"));

	// 몸 판정에 든 캐릭터의 자리를 머티리얼에 넘기는 칸 수 (파라미터 HiddenSphere0 ~ 7). 이보다 많으면 나머지는 높이 판정만 받는다.
	constexpr int32 MaxHiddenSpheres = 8;
	// 캡슐보다 이만큼(cm) 넉넉한 공으로 넘긴다. 캡슐 밖으로 나온 팔과 무기까지 들게 한다.
	constexpr float HiddenSphereMargin = 40.0f;

	FName GetHiddenSphereParameter(const int32 Index)
	{
		static const FName Names[MaxHiddenSpheres] = {
			TEXT("HiddenSphere0"), TEXT("HiddenSphere1"), TEXT("HiddenSphere2"), TEXT("HiddenSphere3"),
			TEXT("HiddenSphere4"), TEXT("HiddenSphere5"), TEXT("HiddenSphere6"), TEXT("HiddenSphere7") };
		return Names[Index];
	}

	TAutoConsoleVariable<int32> CVarSmallOccluders(
		TEXT("as.OcclusionSilhouette.SmallOccluders"),
		-1,
		TEXT("Silhouette behind small occluders (lamp posts, wires, fences, cars). -1: project setting (default), 0: never draw there, 1: draw there too (old behaviour)."));

	TAutoConsoleVariable<int32> CVarSilhouetteDebug(
		TEXT("as.OcclusionSilhouette.Debug"),
		0,
		TEXT("1: draw the occlusion test lines of every character (red = blocked, green = open) and a yellow box over characters counted as hidden by something large."));

	// 가려졌는지 보는 몸의 높이 네 곳: 무릎, 골반, 가슴, 머리. 캡슐 중심에서 잰 높이를 캡슐 반 높이로 나눈 값이다.
	constexpr int32 NumBodyRows = 4;
	constexpr float BodyRowHeights[NumBodyRows] = { -0.56f, -0.10f, 0.36f, 0.80f };

	// 선 하나가 지나칠 수 있는 '가리지 않는 것'(숨긴 지붕 조각, 보이지 않는 충돌체, 다른 캐릭터)의 수.
	constexpr int32 MaxOcclusionPasses = 12;

	// r.CustomDepth 가 이 값이어야 스텐실까지 그려진다.
	constexpr int32 CustomDepthWithStencil = 3;

	/** 캐릭터이거나 캐릭터에 붙은 것(무기)인지. */
	bool IsPartOfPawn(const AActor* Actor)
	{
		for (const AActor* Current = Actor; Current; Current = Current->GetAttachParentActor())
		{
			if (Current->IsA<APawn>())
			{
				return true;
			}
		}
		return false;
	}

	bool MatchesBuildingPackage(const UObject& Asset, const TArray<FString>& Prefixes)
	{
		const FString PackageName = Asset.GetPackage()->GetName();
		return Prefixes.ContainsByPredicate([&PackageName](const FString& Prefix)
		{
			return !Prefix.IsEmpty() && PackageName.StartsWith(Prefix);
		});
	}

	void GatherIndicatorOccluders(const AActor& Actor, const UASOcclusionSilhouetteSettings& Settings,
		bool bCutawayTarget, bool bLevelPlaced, TArray<TWeakObjectPtr<UPrimitiveComponent>>& OutComponents)
	{
		if (IsPartOfPawn(&Actor) || Actor.IsA<AASMassMonsterSkeletalPresentationActor>())
		{
			return;
		}

		const FName BuildingTag = Settings.BuildingOccluderTag;
		const bool bWholeBuilding = bCutawayTarget || (!BuildingTag.IsNone() && Actor.ActorHasTag(BuildingTag))
			|| MatchesBuildingPackage(*Actor.GetClass(), Settings.BuildingActorPackagePrefixes);
		TInlineComponentArray<UMeshComponent*> Meshes(&Actor, bWholeBuilding || bLevelPlaced);
		for (UMeshComponent* Mesh : Meshes)
		{
			if (!IsValid(Mesh))
			{
				continue;
			}

			const UStaticMeshComponent* StaticMesh = Cast<UStaticMeshComponent>(Mesh);
			const bool bBuilding = StaticMesh && StaticMesh->GetStaticMesh()
				&& (bWholeBuilding || (!BuildingTag.IsNone() && Mesh->ComponentHasTag(BuildingTag))
					|| MatchesBuildingPackage(*StaticMesh->GetStaticMesh(), Settings.BuildingMeshPackagePrefixes));
			// Level props can be decorative with no collision. Spawned meshes must have world collision.
			const ECollisionChannel ObjectType = Mesh->GetCollisionObjectType();
			const bool bWorldGeometry = bLevelPlaced || (Mesh->IsQueryCollisionEnabled()
				&& (ObjectType == ECC_WorldStatic || ObjectType == ECC_WorldDynamic)
				&& Mesh->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);
			if (bBuilding || (bWorldGeometry && Mesh->bRenderInMainPass && !Mesh->bVisibleInSceneCaptureOnly
				&& !Mesh->ComponentHasTag(NoSilhouetteTag) && !IsPartOfPawn(Mesh->GetOwner())
				&& !FASMonsterIndicatorGroundProjection::IsTelegraphGround(*Mesh)))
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

	OccluderSpawnHandle = InWorld.AddOnActorSpawnedHandler(
		FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::QueueOccluderActor));
	OccluderDestroyHandle = InWorld.AddOnActorDestroyedHandler(
		FOnActorDestroyed::FDelegate::CreateUObject(this, &ThisClass::UnregisterOccluderActor));
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &ThisClass::HandleOccluderLevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &ThisClass::HandleOccluderLevelRemoved);
	for (ULevel* Level : InWorld.GetLevels())
	{
		HandleOccluderLevelAdded(Level, &InWorld);
	}
}

void UASOcclusionSilhouetteSubsystem::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	if (UWorld* World = GetWorld())
	{
		if (OccluderSpawnHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(OccluderSpawnHandle);
			World->RemoveOnActorDestroyedHandler(OccluderDestroyHandle);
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
	HiddenCharacters.Reset();
	SentHiddenSpheres.Reset();
	OccluderSources.Reset();
	PendingOccluderActors.Reset();
	IndicatorOccluders.Reset();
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

	// 실루엣 표시를 꺼도 스텐실은 계속 건다 (예고선이 캐릭터에 가려지는 판정이 그 값을 쓴다).
	const bool bShowSilhouettes = IsFeatureEnabled();
	if (!bShowSilhouettes && PostProcessVolume)
	{
		RemovePostProcess();
	}
	if (bShowSilhouettes)
	{
		UpdateHiddenSpheres();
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
	SilhouetteMaterial->SetScalarParameterValue(SilhouetteOpacityParameter, Settings->Opacity);
	SilhouetteMaterial->SetScalarParameterValue(DepthBiasParameter, Settings->DepthBias);

	// 높이 판정(픽셀 단위 규칙)의 값이다. 몸 판정은 RefreshTargets 에서 캐릭터 단위로 하고 UpdateHiddenSpheres 가 넘긴다.
	// PixelRule 이 0 이면 머티리얼은 가려진 픽셀을 모두 칠한다 (예전 방식).
	SilhouetteMaterial->SetScalarParameterValue(PixelRuleParameter, ShouldIgnoreSmallOccluders() ? 1.0f : 0.0f);
	SilhouetteMaterial->SetScalarParameterValue(FarGapParameter, Settings->FarOccluderGap);
	SilhouetteMaterial->SetScalarParameterValue(SmallWidthParameter, Settings->SmallOccluderWidth);
	SilhouetteMaterial->SetScalarParameterValue(SmallThicknessParameter, Settings->SmallOccluderThickness);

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

	// 몸 판정은 실루엣을 그리고 작은 물체를 무시하는 설정일 때만 한다 (예전 방식에서는 머티리얼이 가려진 픽셀을 다 칠한다).
	const bool bIgnoreSmall = IsFeatureEnabled() && ShouldIgnoreSmallOccluders();
	FVector CameraLocation = FVector::ZeroVector;
	const bool bHasCamera = bIgnoreSmall && GetLocalCameraLocation(CameraLocation);

	TSet<TWeakObjectPtr<const AActor>> NowHidden;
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

		// 몸 판정에 든 캐릭터는 자리를 머티리얼에 넘겨서 (UpdateHiddenSpheres) 가려진 곳을 모두 칠하게 한다.
		if (bHasCamera && IsHiddenByLargeOccluder(Character, CameraLocation, HiddenCharacters.Contains(Character)))
		{
			NowHidden.Add(Character);
		}
		MarkActor(Character, Team.GetId() == LocalTeam ? AllyStencil : EnemyStencil, Seen);
	}
	HiddenCharacters = MoveTemp(NowHidden);

	// Mass 몬스터는 캡슐이 없어 몸 판정을 하지 않는다: 가까이 있을 때의 스켈레탈 표시 액터도, 멀리 있을 때의 인스턴스 메시도
	// 높이 판정만 받는다.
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
	HiddenCharacters.Reset();
}

void UASOcclusionSilhouetteSubsystem::UpdateHiddenSpheres()
{
	if (!SilhouetteMaterial)
	{
		return;
	}

	TArray<FLinearColor, TInlineAllocator<MaxHiddenSpheres>> Spheres;
	for (const TWeakObjectPtr<const AActor>& Hidden : HiddenCharacters)
	{
		if (Spheres.Num() >= MaxHiddenSpheres)
		{
			break;
		}
		const ACharacter* Character = Cast<ACharacter>(Hidden.Get());
		if (const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr)
		{
			const FVector Center = Capsule->GetComponentLocation();
			const float Radius = FMath::Max(Capsule->GetScaledCapsuleHalfHeight(), Capsule->GetScaledCapsuleRadius()) + HiddenSphereMargin;
			Spheres.Emplace(static_cast<float>(Center.X), static_cast<float>(Center.Y), static_cast<float>(Center.Z), Radius);
		}
	}
	// 남는 칸은 반지름 0 으로 비운다.
	Spheres.SetNumZeroed(MaxHiddenSpheres);

	SentHiddenSpheres.SetNumZeroed(MaxHiddenSpheres);
	for (int32 Index = 0; Index < MaxHiddenSpheres; ++Index)
	{
		if (!SentHiddenSpheres[Index].Equals(Spheres[Index], 0.0f))
		{
			SentHiddenSpheres[Index] = Spheres[Index];
			SilhouetteMaterial->SetVectorParameterValue(GetHiddenSphereParameter(Index), Spheres[Index]);
		}
	}
}

bool UASOcclusionSilhouetteSubsystem::ShouldIgnoreSmallOccluders() const
{
	const int32 Override = CVarSmallOccluders.GetValueOnGameThread();
	return Override < 0 ? GetDefault<UASOcclusionSilhouetteSettings>()->bIgnoreSmallOccluders : Override == 0;
}

bool UASOcclusionSilhouetteSubsystem::GetLocalCameraLocation(FVector& OutLocation) const
{
	if (const UWorld* World = GetWorld())
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			if (Controller && Controller->IsLocalController() && Controller->PlayerCameraManager)
			{
				OutLocation = Controller->PlayerCameraManager->GetCameraLocation();
				return true;
			}
		}
	}
	return false;
}

bool UASOcclusionSilhouetteSubsystem::IsHiddenByLargeOccluder(const AASCharacterBase* Character,
	const FVector& CameraLocation, const bool bWasHidden) const
{
	const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
	// 시야 밖이라 숨긴 캐릭터는 메시가 그려지지 않으므로 볼 필요가 없다.
	if (!Capsule || Character->IsHidden())
	{
		return false;
	}

	const int32 EnterRows = FMath::Clamp(GetDefault<UASOcclusionSilhouetteSettings>()->HiddenBodyRows, 1, NumBodyRows);
	// 이미 가려진 것으로 보던 캐릭터는 한 단계 낮은 조건으로 계속 가려진 것으로 본다.
	const int32 NeededRows = bWasHidden ? FMath::Max(1, EnterRows - 1) : EnterRows;
	const int32 HiddenRows = CountHiddenRows(Capsule->GetComponentLocation(), Capsule->GetScaledCapsuleHalfHeight(),
		Capsule->GetScaledCapsuleRadius(), CameraLocation, Character, bWasHidden, NeededRows);
	const bool bHidden = HiddenRows >= NeededRows;

#if ENABLE_DRAW_DEBUG
	if (bHidden && CVarSilhouetteDebug.GetValueOnGameThread() != 0)
	{
		const float DebugTime = FMath::Max(0.05f, GetDefault<UASOcclusionSilhouetteSettings>()->ScanInterval) + 0.02f;
		DrawDebugBox(GetWorld(), Capsule->GetComponentLocation(),
			FVector(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()),
			FColor::Yellow, false, DebugTime, SDPG_Foreground, 2.0f);
	}
#endif
	return bHidden;
}

int32 UASOcclusionSilhouetteSubsystem::CountHiddenRows(const FVector& CapsuleCenter, const float CapsuleHalfHeight,
	const float CapsuleRadius, const FVector& CameraLocation, const AActor* IgnoredActor, const bool bRelaxed,
	const int32 StopAtRows) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}

	const UASOcclusionSilhouetteSettings* Settings = GetDefault<UASOcclusionSilhouetteSettings>();

	// 화면에서 본 몸의 좌우 방향: 카메라를 보는 방향과 직각인 수평 방향.
	// 폭을 캡슐 반지름 이하로 잡으므로 선의 시작점은 늘 캡슐 안이고, 옆에 붙은 벽 속에서 시작하는 일이 없다.
	FVector Side = FVector::CrossProduct(CameraLocation - CapsuleCenter, FVector::UpVector).GetSafeNormal();
	if (Side.IsNearlyZero())
	{
		Side = FVector::RightVector;
	}
	Side *= CapsuleRadius * FMath::Clamp(Settings->BodyWidthScale, 0.1f, 1.0f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASSilhouetteOcclusion), true);
	if (IgnoredActor)
	{
		Params.AddIgnoredActor(IgnoredActor);
		TArray<AActor*> Attached;
		IgnoredActor->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
	}

#if ENABLE_DRAW_DEBUG
	const bool bDebug = CVarSilhouetteDebug.GetValueOnGameThread() != 0;
	const float DebugTime = FMath::Max(0.05f, Settings->ScanInterval) + 0.02f;
#endif

	// 몸의 한 점에서 카메라까지 가는 선이 화면에 보이는 물체에 막히는지 (충돌이 있는 것만 걸린다).
	const auto IsBlocked = [&](const FVector& Start)
	{
		bool bBlocked = false;
		for (int32 Pass = 0; Pass < MaxOcclusionPasses; ++Pass)
		{
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, Start, CameraLocation, ECC_Visibility, Params))
			{
				break;
			}
			if (IsVisibleOccluder(Hit))
			{
				bBlocked = true;
				break;
			}
			const UPrimitiveComponent* Component = Hit.GetComponent();
			if (!Component)
			{
				break;
			}
			// 가리지 않는 것은 지나친다. 이 캐릭터의 나머지 선에서도 지나친다.
			Params.AddIgnoredComponent(Component);
		}
#if ENABLE_DRAW_DEBUG
		if (bDebug)
		{
			const FVector Direction = (CameraLocation - Start).GetSafeNormal();
			DrawDebugLine(World, Start, Start + Direction * 90.0f, bBlocked ? FColor::Red : FColor::Green, false, DebugTime,
				SDPG_Foreground, 2.5f);
		}
#endif
		return bBlocked;
	};

	int32 HiddenRows = 0;
	for (int32 Row = 0; Row < NumBodyRows; ++Row)
	{
		// 필요한 수에 닿았거나, 남은 높이가 다 가려져 있어도 모자라면 더 볼 필요가 없다.
		if (StopAtRows > 0 && (HiddenRows >= StopAtRows || HiddenRows + (NumBodyRows - Row) < StopAtRows))
		{
			break;
		}
		const FVector Point = CapsuleCenter + FVector(0.0, 0.0, CapsuleHalfHeight * BodyRowHeights[Row]);
		if (!IsBlocked(Point))
		{
			continue;
		}
		const bool bLeft = IsBlocked(Point - Side);
		const bool bRight = IsBlocked(Point + Side);
		// 새로 가려진 것으로 보려면 몸 폭 전체가(양옆 모두), 유지하는 데는 가운데와 한쪽만 막혀도 된다.
		if (bRelaxed ? (bLeft || bRight) : (bLeft && bRight))
		{
			++HiddenRows;
		}
	}
	return HiddenRows;
}

int32 UASOcclusionSilhouetteSubsystem::DebugCountHiddenRows(const UObject* WorldContextObject, const FVector CapsuleCenter,
	const float CapsuleHalfHeight, const float CapsuleRadius, const FVector CameraLocation)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UASOcclusionSilhouetteSubsystem* Subsystem = World ? World->GetSubsystem<UASOcclusionSilhouetteSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return -1;
	}
	return Subsystem->CountHiddenRows(CapsuleCenter, CapsuleHalfHeight, CapsuleRadius, CameraLocation, nullptr, false, 0);
}

bool UASOcclusionSilhouetteSubsystem::IsVisibleOccluder(const FHitResult& Hit)
{
	const UPrimitiveComponent* Component = Hit.GetComponent();
	// 지붕 걷어내기(AASBuildingCutaway)는 부품의 Visibility 를 끈다. 충돌은 남아 있으므로 여기서 거른다.
	if (!Component || !Component->IsVisible())
	{
		return false;
	}
	// 충돌 전용 도형과 볼륨은 화면에 그려지지 않는다.
	if (Component->IsA<UShapeComponent>() || Component->IsA<UBrushComponent>())
	{
		return false;
	}
	if (const AActor* Owner = Component->GetOwner())
	{
		// 다른 캐릭터와 그 캐릭터가 든 것은 가리는 물체로 보지 않는다.
		if (Owner->IsHidden() || IsPartOfPawn(Owner))
		{
			return false;
		}
	}
	return true;
}

void UASOcclusionSilhouetteSubsystem::QueueOccluderActor(AActor* Actor)
{
	if (IsValid(Actor))
	{
		PendingOccluderActors.Add(Actor);
	}
}

void UASOcclusionSilhouetteSubsystem::RegisterOccluderActor(AActor* Actor, bool bLevelPlaced)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
	{
		return;
	}

	const UASOcclusionSilhouetteSettings& Settings = *GetDefault<UASOcclusionSilhouetteSettings>();
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Components;
	GatherIndicatorOccluders(*Actor, Settings, false, bLevelPlaced, Components);
	if (const AASBuildingCutaway* Cutaway = Cast<AASBuildingCutaway>(Actor))
	{
		for (const AActor* Target : Cutaway->GetTargetActors())
		{
			if (IsValid(Target) && Target->GetWorld() == GetWorld())
			{
				GatherIndicatorOccluders(*Target, Settings, true, false, Components);
			}
		}
	}

	if (Components.IsEmpty())
	{
		bIndicatorOccludersDirty |= OccluderSources.Remove(Actor) > 0;
	}
	else
	{
		OccluderSources.Add(Actor, MoveTemp(Components));
		bIndicatorOccludersDirty = true;
	}
}

void UASOcclusionSilhouetteSubsystem::UnregisterOccluderActor(AActor* Actor)
{
	PendingOccluderActors.Remove(Actor);
	bIndicatorOccludersDirty |= OccluderSources.Remove(Actor) > 0;
}

void UASOcclusionSilhouetteSubsystem::HandleOccluderLevelAdded(ULevel* Level, UWorld* World)
{
	if (World == GetWorld() && Level)
	{
		for (AActor* Actor : Level->Actors)
		{
			PendingOccluderActors.Remove(Actor);
			RegisterOccluderActor(Actor, true);
		}
		bIndicatorOccludersDirty = true;
	}
}

void UASOcclusionSilhouetteSubsystem::HandleOccluderLevelRemoved(ULevel* Level, UWorld* World)
{
	if (World != GetWorld())
	{
		return;
	}

	if (Level)
	{
		for (AActor* Actor : Level->Actors)
		{
			UnregisterOccluderActor(Actor);
		}
	}
	else
	{
		OccluderSources.Reset();
		PendingOccluderActors.Reset();
	}
	bIndicatorOccludersDirty = true;
}

const TArray<TWeakObjectPtr<UPrimitiveComponent>>& UASOcclusionSilhouetteSubsystem::GetIndicatorOccluders()
{
	// Deferred actor construction can add the meshes after the spawn callback.
	for (auto Pending = PendingOccluderActors.CreateIterator(); Pending; ++Pending)
	{
		AActor* Actor = Pending->Get();
		if (!Actor || Actor->IsActorInitialized())
		{
			RegisterOccluderActor(Actor, false);
			Pending.RemoveCurrent();
		}
	}

	if (bIndicatorOccludersDirty)
	{
		TSet<TWeakObjectPtr<UPrimitiveComponent>> Components;
		for (const auto& Source : OccluderSources)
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
		IndicatorOccluders = Components.Array();
		bIndicatorOccludersDirty = false;
	}
	return IndicatorOccluders;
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
