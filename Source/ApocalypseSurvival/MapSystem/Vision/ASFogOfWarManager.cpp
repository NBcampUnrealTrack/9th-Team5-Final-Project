#include "MapSystem/Vision/ASFogOfWarManager.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ApocalypseSurvival.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "Core/Framework/ASGameMode.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Vision/ASBushArea.h"
#include "MapSystem/Vision/ASFogDisplayComponent.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

AASFogOfWarManager::AASFogOfWarManager()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetCanBeDamaged(false);

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	FogDisplayComponent = CreateDefaultSubobject<UASFogDisplayComponent>(TEXT("FogDisplay"));
}

void AASFogOfWarManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AASFogOfWarManager, VisionDefinition);
	DOREPLIFETIME(AASFogOfWarManager, bWallOcclusionEnabled);
	DOREPLIFETIME(AASFogOfWarManager, bDebugMapRevealed);
	DOREPLIFETIME(AASFogOfWarManager, ExploredResetCount);
	DOREPLIFETIME(AASFogOfWarManager, NightBlend);
}

void AASFogOfWarManager::ServerSetVisionDefinition(UASVisionDefinition* InVisionDefinition)
{
	if (!HasAuthority())
	{
		return;
	}
	if (!InVisionDefinition && bHasAppliedVisionDefinition)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Fog manager '%s' ignored a null VisionDefinition after applying a valid definition."),
			*GetPathName());
		return;
	}
	VisionDefinition = InVisionDefinition;
	if (HasActorBegunPlay())
	{
		EnsureConfigured();
	}
	ForceNetUpdate();
}

void AASFogOfWarManager::SetWallOcclusionEnabled(bool bEnabled)
{
	if (!HasAuthority() || bWallOcclusionEnabled == bEnabled)
	{
		return;
	}
	bWallOcclusionEnabled = bEnabled;
	ForceNetUpdate();
	UE_LOG(LogApocalypseSurvival, Log, TEXT("Wall occlusion %s."), bEnabled ? TEXT("enabled") : TEXT("disabled"));
}

void AASFogOfWarManager::SetDebugMapRevealed(bool bEnabled)
{
#if !UE_BUILD_SHIPPING
	if (!HasAuthority() || bDebugMapRevealed == bEnabled) return;
	bDebugMapRevealed = bEnabled;
	OnRep_DebugMapRevealed();
	if (HasActorBegunPlay()) UpdateVision();
	ForceNetUpdate();
#endif
}

void AASFogOfWarManager::OnRep_DebugMapRevealed()
{
	FogDisplayComponent->SetDebugMapRevealed(bDebugMapRevealed);
	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		Subsystem->RefreshFogMaterials();
	}
}

void AASFogOfWarManager::SetNight(bool bNight, bool bImmediate)
{
	const float BlendSeconds = VisionDefinition ? VisionDefinition->Settings.DayNightBlendSeconds : 0.0f;
	SetNight(bNight, bImmediate, BlendSeconds);
}

void AASFogOfWarManager::SetNight(bool bNight, bool bImmediate, float BlendSeconds)
{
	const float Target = bNight ? 1.0f : 0.0f;
	if (!HasAuthority() || (Target == NightBlend.ToAlpha && (!bImmediate || NightBlend.FromAlpha == Target)))
	{
		return;
	}

	const double Now = UASVisionFunctionLibrary::GetServerTimeSeconds(this);
	NightBlend.FromAlpha = bImmediate ? Target : NightBlend.Evaluate(Now);
	NightBlend.ToAlpha = Target;
	NightBlend.StartServerTime = Now;
	NightBlend.BlendSeconds = !bImmediate && FMath::IsFinite(BlendSeconds) ? FMath::Max(0.0f, BlendSeconds) : 0.0f;
	ForceNetUpdate();
	UE_LOG(LogApocalypseSurvival, Log, TEXT("Vision night target %.0f (from %.3f, immediate=%s)."),
		Target, NightBlend.FromAlpha, bImmediate ? TEXT("true") : TEXT("false"));
}

float AASFogOfWarManager::GetNightAlpha() const
{
	return NightBlend.Evaluate(UASVisionFunctionLibrary::GetServerTimeSeconds(this));
}

void AASFogOfWarManager::ResetExploredForAllPlayers()
{
	if (!HasAuthority())
	{
		return;
	}
	++ExploredResetCount;
	ResetExplored();
	ForceNetUpdate();
}

void AASFogOfWarManager::OnRep_ExploredResetCount()
{
	ResetExplored();
}

void AASFogOfWarManager::BeginPlay()
{
	Super::BeginPlay();

	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		const AASFogOfWarManager* Existing = Subsystem->GetFogOfWarManager();
		if (Existing && Existing != this)
		{
			bDuplicateManager = true;
			UE_LOG(LogApocalypseSurvival, Error, TEXT("Fog manager '%s' is inactive because '%s' is already registered."),
				*GetPathName(), *Existing->GetPathName());
			return;
		}
		Subsystem->SetFogOfWarManager(this);
	}

	// 시야 정의가 복제될 때까지 낮은 빈도로 확인한 뒤 UpdateHz로 전환한다.
	ActiveInterval = 0.25f;
	GetWorldTimerManager().SetTimer(VisionTimerHandle, this, &AASFogOfWarManager::UpdateVision, ActiveInterval, true);
	EnsureConfigured();
}

void AASFogOfWarManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld(); World && ActorSpawnedDelegateHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(ActorSpawnedDelegateHandle);
	}
	ActorSpawnedDelegateHandle.Reset();

	if (UWorld* World = GetWorld(); World && FogExemptSpawnedHandle.IsValid())
	{
		World->RemoveOnActorSpawnedHandler(FogExemptSpawnedHandle);
	}
	FogExemptSpawnedHandle.Reset();

	GetWorldTimerManager().ClearTimer(VisionTimerHandle);
	FogDisplayComponent->RemoveWorldFog();

	if (UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
	{
		if (Subsystem->GetFogOfWarManager() == this)
		{
			Subsystem->SetFogOfWarManager(nullptr);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void AASFogOfWarManager::UpdateVision()
{
	if (!EnsureConfigured(true))
	{
		return;
	}

	if (HasAuthority())
	{
		ServerEvaluateVisibility();
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		FogDisplayComponent->UpdateLocalMask();
		FogDisplayComponent->UpdateWorldFog();
		if (const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
		{
			for (UASVisibilityComponent* Target : Subsystem->GetVisibilityTargets())
			{
				Target->RefreshFogPresentation();
			}
		}
	}
}

bool AASFogOfWarManager::EnsureConfigured(bool bLogMissingDefinition)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASFogOfWar_EnsureConfigured);
	if (bDuplicateManager)
	{
		return false;
	}

	TArray<FString> Errors;
	if (!VisionDefinition)
	{
		// 복제나 같은 프레임의 설정을 기다리고, 서버 타이머에서만 빈 설정을 보고한다.
		if (!HasAuthority() || !bLogMissingDefinition)
		{
			return false;
		}
		Errors.Add(TEXT("VisionDefinition is null."));
	}
	else
	{
		// 타이머에서 설정을 다시 검사하더라도 같은 정의의 경고를 반복하지 않는다.
		const bool bDefinitionChanged = LastValidatedVisionDefinition.Get() != VisionDefinition.Get();
		TArray<FString> Warnings;
		VisionDefinition->ValidateDefinition(Errors, bDefinitionChanged ? &Warnings : nullptr);
		if (bDefinitionChanged)
		{
			LastValidatedVisionDefinition = VisionDefinition.Get();
			for (const FString& Warning : Warnings)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("%s"), *Warning);
			}
		}
	}
	if (Errors.Num() > 0)
	{
		if (!bConfigurationErrorLogged)
		{
			bConfigurationErrorLogged = true;
			UE_LOG(LogApocalypseSurvival, Error, TEXT("Vision configuration failed with %d error(s); visibility is not evaluated."), Errors.Num());
			for (const FString& Error : Errors)
			{
				UE_LOG(LogApocalypseSurvival, Error, TEXT("  %s"), *Error);
			}
		}
		FogDisplayComponent->RemoveWorldFog();
		return false;
	}
	bHasAppliedVisionDefinition = true;

	if (HasAuthority())
	{
		if (const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
		{
			for (AASBushArea* Bush : Subsystem->GetBushes())
			{
				Bush->ValidateVisionWalls(*VisionDefinition);
			}
		}
	}

	if (HasAuthority() && !bWallOcclusionInitialized)
	{
		bWallOcclusionInitialized = true;
		SetWallOcclusionEnabled(VisionDefinition->Settings.bWallOcclusionByDefault);
	}
	if (const UASMapDefinition* MapDefinition = UASMapFunctionLibrary::GetMapDefinition(this))
	{
		FogDisplayComponent->Configure(VisionDefinition, MapDefinition->MapWorldMin, MapDefinition->MapWorldMax);
	}

	if (GetNetMode() != NM_DedicatedServer && !bFogExemptInitialized)
	{
		if (UWorld* World = GetWorld())
		{
			bFogExemptInitialized = true;
			FogExemptSpawnedHandle = World->AddOnActorSpawnedHandler(
				FOnActorSpawned::FDelegate::CreateUObject(this, &AASFogOfWarManager::MarkFogExemptActor));

			for (AActor* Actor : TActorRange<AActor>(World))
			{
				MarkFogExemptActor(Actor);
			}
		}
	}

	const float WantedInterval = 1.0f / FMath::Clamp(VisionDefinition->Settings.UpdateHz, 1.0f, 60.0f);
	if (!FMath::IsNearlyEqual(WantedInterval, ActiveInterval))
	{
		ActiveInterval = WantedInterval;
		GetWorldTimerManager().SetTimer(VisionTimerHandle, this, &AASFogOfWarManager::UpdateVision, ActiveInterval, true);
	}

	if (HasAuthority() && !bAutoAttachInitialized)
	{
		if (UWorld* World = GetWorld())
		{
			bAutoAttachInitialized = true;
			ActorSpawnedDelegateHandle = World->AddOnActorSpawnedHandler(
				FOnActorSpawned::FDelegate::CreateWeakLambda(this, [this](AActor* Actor)
				{
					AutoAttachVisionComponents(Actor);
				}));

			int32 AttachedCount = 0;
			for (AActor* Actor : TActorRange<AActor>(World))
			{
				AttachedCount += AutoAttachVisionComponents(Actor);
			}
			UE_LOG(LogApocalypseSurvival, Log, TEXT("Vision auto attach initial scan added %d component(s)."), AttachedCount);
		}
	}

	return true;
}

int32 AASFogOfWarManager::AutoAttachVisionComponents(AActor* Actor)
{
	if (!HasAuthority() || !VisionDefinition || !IsValid(Actor) || Actor->IsActorBeingDestroyed())
	{
		return 0;
	}

	const auto Matches = [Actor](const TArray<TSubclassOf<AActor>>& Classes)
	{
		return Classes.ContainsByPredicate([Actor](const TSubclassOf<AActor>& ActorClass)
		{
			return ActorClass && Actor->IsA(ActorClass.Get());
		});
	};

	int32 AttachedCount = 0;
	if (!Actor->FindComponentByClass<UASVisionSourceComponent>() && Matches(VisionDefinition->AutoVisionSourceClasses))
	{
		UASVisionSourceComponent* Component = NewObject<UASVisionSourceComponent>(Actor, TEXT("AutoVisionSource"));
		Actor->AddInstanceComponent(Component);
		// 이미 시작한 액터는 즉시, 지연 스폰 액터는 소유자와 함께 BeginPlay를 실행한다.
		Component->RegisterComponent();
		++AttachedCount;
	}

	if (!Actor->FindComponentByClass<UASVisibilityComponent>() && Matches(VisionDefinition->AutoVisibilityTargetClasses))
	{
		UASVisibilityComponent* Component = NewObject<UASVisibilityComponent>(Actor, TEXT("AutoVisibility"));
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		++AttachedCount;
	}

	return AttachedCount;
}

void AASFogOfWarManager::MarkFogExemptActor(AActor* Actor)
{
	if (!VisionDefinition || VisionDefinition->FogExemptActorClasses.IsEmpty() || !IsValid(Actor) || Actor->IsActorBeingDestroyed())
	{
		return;
	}

	if (!VisionDefinition->FogExemptActorClasses.ContainsByPredicate([Actor](const TSubclassOf<AActor>& ActorClass)
	{
		return ActorClass && Actor->IsA(ActorClass.Get());
	}))
	{
		return;
	}

	const auto ApplyStencil = [StencilValue = VisionDefinition->FogExemptStencilValue](AActor* Target)
	{
		TInlineComponentArray<UPrimitiveComponent*> Primitives(Target);
		for (UPrimitiveComponent* Primitive : Primitives)
		{
			Primitive->SetCustomDepthStencilValue(StencilValue);
			Primitive->SetRenderCustomDepth(true);
		}
	};
	ApplyStencil(Actor);

	// BeginPlay나 OnRep에서 뒤늦게 추가된 컴포넌트에도 다음 틱에 적용한다.
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
		[this, WeakActor = TWeakObjectPtr<AActor>(Actor), ApplyStencil]()
		{
			if (AActor* Target = WeakActor.Get(); FogExemptSpawnedHandle.IsValid() && Target && !Target->IsActorBeingDestroyed())
			{
				ApplyStencil(Target);
			}
		}));
}

UTexture2D* AASFogOfWarManager::GetFogTexture() const
{
	return FogDisplayComponent->GetFogTexture();
}

FASFogMaterialState AASFogOfWarManager::GetFogMaterialState() const
{
	return FogDisplayComponent ? FogDisplayComponent->GetMaterialState() : FASFogMaterialState();
}

bool AASFogOfWarManager::IsLocationExplored(const FVector& Location) const
{
	return FogDisplayComponent->IsLocationExplored(Location);
}

bool AASFogOfWarManager::IsLocationVisibleLocally(const FVector& Location) const
{
	if (!FogDisplayComponent->IsLocationVisibleLocally(Location))
	{
		return false;
	}
	if (bDebugMapRevealed || !IsWallOcclusionEnabled())
	{
		return true;
	}
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	if (!Subsystem || !VisionDefinition)
	{
		return false;
	}

	if (LocalTeamVisionSourcesFrame != GFrameCounter)
	{
		LocalTeamVisionSources.Reset();
		LocalTeamVisionSourcesFrame = GFrameCounter;
		const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
		const float NightAlpha = GetNightAlpha();
		for (const UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
		{
			if (!IsValid(Source) || Source->GetTeamId() != LocalTeam || !Source->IsProvidingVision())
			{
				continue;
			}
			const AActor* SourceOwner = Source->GetOwner();
			if (IsValid(SourceOwner))
			{
				LocalTeamVisionSources.Add(FLocalTeamVisionSource{SourceOwner->GetActorLocation(),
					Source->GetVisionRadius(VisionDefinition->Settings, NightAlpha), TWeakObjectPtr<const AActor>(SourceOwner)});
			}
		}
	}

	const FVector TraceOffset(0.0, 0.0, VisionDefinition->Settings.TraceHeightOffset);
	const FVector TargetLocation = Location + TraceOffset;
	for (const FLocalTeamVisionSource& Source : LocalTeamVisionSources)
	{
		const AActor* SourceOwner = Source.Owner.Get();
		if (!SourceOwner || FVector::DistSquared2D(Source.Location, Location) > FMath::Square(Source.Radius))
		{
			continue;
		}
		// 부채꼴 광선 사이의 얇은 벽도 논리 시야를 가린다.
		FHitResult Hit;
		if (!TraceVisionWall(Hit, Source.Location + TraceOffset, TargetLocation, SourceOwner))
		{
			return true;
		}
	}
	return false;
}

bool AASFogOfWarManager::IsTargetVisibleOnLocalMap(const UASVisibilityComponent* Target) const
{
	const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
	if (!Target || !Target->GetOwner() || !Target->IsVisibleToTeam(LocalTeam))
	{
		return false;
	}
	if (Target->IsAlwaysVisible() || IsDebugMapRevealed())
	{
		return true;
	}

	if (MapSharedVisionFrame != GFrameCounter)
	{
		MapSharedVisionFrame = GFrameCounter;
		bHasJammedSharedVisionSource = false;
		if (const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this))
		{
			const UASVisionSourceComponent* LocalSource = FogDisplayComponent->GetLocalVisionSource();
			for (const UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
			{
				if (Source != LocalSource && Source->GetTeamId() == LocalTeam && Source->IsProvidingVision()
					&& ASMapAbilityUtils::HasJammedTag(Source->GetOwner()))
				{
					bHasJammedSharedVisionSource = true;
					break;
				}
			}
		}
	}
	// 표시 마스크는 전파 방해 중인 팀원 시야를 이미 제외하고 벽 차폐도 반영했다. 마커마다 트레이스하지 않는다.
	return !bHasJammedSharedVisionSource
		|| FogDisplayComponent->IsLocationVisibleLocally(Target->GetOwner()->GetActorLocation());
}

bool AASFogOfWarManager::IsLocationConcealedByBushLocally(const FVector& Location) const
{
	if (bDebugMapRevealed) return false;
	if (!VisionDefinition)
	{
		return false;
	}
	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	if (!Subsystem)
	{
		return false;
	}

	if (LocalTeamBushSourcesFrame != GFrameCounter)
	{
		LocalTeamBushSources.Reset();
		LocalTeamBushSourcesFrame = GFrameCounter;
		const int32 LocalTeam = UASVisionFunctionLibrary::GetLocalTeamId(this);
		const float NightAlpha = GetNightAlpha();
		for (const UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
		{
			if (!IsValid(Source) || Source->GetTeamId() != LocalTeam
				|| !Source->IsProvidingVision())
			{
				continue;
			}
			const AActor* SourceOwner = Source->GetOwner();
			if (!IsValid(SourceOwner))
			{
				continue;
			}
			const FVector SourceLocation = SourceOwner->GetActorLocation();
			const FName SourceBushId = Subsystem->FindBushIdAtLocation(SourceLocation);
			if (SourceBushId != NAME_None)
			{
				LocalTeamBushSources.FindOrAdd(SourceBushId).Add(FLocalTeamBushSource{
					FVector2D(SourceLocation), Source->GetVisionRadius(VisionDefinition->Settings, NightAlpha)});
			}
		}
	}

	const FName BushId = Subsystem->FindBushIdAtLocation(Location);
	if (BushId == NAME_None)
	{
		return false;
	}
	// 수풀 안에는 시야 벽이 없다는 배치 규칙에 의존해 벽 추적을 생략한다(ValidateVisionWalls에서 경계 중첩 경고).
	if (const TArray<FLocalTeamBushSource>* Sources = LocalTeamBushSources.Find(BushId))
	{
		for (const FLocalTeamBushSource& Source : *Sources)
		{
			if (FVector2D::DistSquared(Source.Location, FVector2D(Location)) <= FMath::Square(Source.Radius))
			{
				return false;
			}
		}
	}
	return true;
}

bool AASFogOfWarManager::IsLocationInLocalVisionBuffer(const FVector& Location) const
{
	return FogDisplayComponent->IsLocationInLocalVisionBuffer(Location);
}

bool AASFogOfWarManager::IsLocationSeenForSpawning(const FVector& Location) const
{
	return FogDisplayComponent->IsLocationSeenForSpawning(Location);
}

bool AASFogOfWarManager::HasLocalVisionMask() const
{
	return FogDisplayComponent->HasLocalVisionMask();
}

void AASFogOfWarManager::ResetExplored()
{
	FogDisplayComponent->ResetExplored();
}

bool AASFogOfWarManager::CanSourceSeeTarget(
	const UASVisionSourceComponent* Source,
	const UASVisibilityComponent* Target,
	FName SourceBush,
	TOptional<FName>& TargetBush,
	double ServerTime,
	bool bWallOcclusion,
	float NightAlpha) const
{
	const AActor* SourceActor = Source ? Source->GetOwner() : nullptr;
	const AActor* TargetActor = Target ? Target->GetOwner() : nullptr;
	if (!SourceActor || !TargetActor || !VisionDefinition)
	{
		return false;
	}

	const FVector SourceLocation = SourceActor->GetActorLocation();
	const FVector TargetLocation = TargetActor->GetActorLocation();
	const float Radius = Source->GetVisionRadius(VisionDefinition->Settings, NightAlpha);

	if (FVector::DistSquared2D(SourceLocation, TargetLocation) > FMath::Square(Radius))
	{
		return false;
	}

	// 수풀 은폐는 벽 옵션과 독립적이며 공격 노출로만 해제된다. 대상 수풀은 범위 안에 들어온 첫 소스에서만 찾는다.
	if (!TargetBush.IsSet())
	{
		const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
		TargetBush = Subsystem ? Subsystem->FindBushIdAtLocation(TargetLocation) : NAME_None;
	}
	const bool bRevealed = Target->GetRevealEndServerTime() > ServerTime;
	if (!TargetBush->IsNone() && !bRevealed && SourceBush != *TargetBush)
	{
		return false;
	}

	// 노출은 벽이나 거리 조건을 우회하지 않는다.
	if (bWallOcclusion && IsBlockedByWall(GetTraceLocation(SourceActor), GetTraceLocation(TargetActor), SourceActor, TargetActor))
	{
		return false;
	}

	return true;
}

void AASFogOfWarManager::ServerEvaluateVisibility()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASFogOfWar_ServerEvaluate);

	const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
	const UWorld* World = GetWorld();
	if (!Subsystem || !HasAuthority() || !VisionDefinition || !World)
	{
		return;
	}

	const bool bWallOcclusion = IsWallOcclusionEnabled();
	const double Now = UASVisionFunctionLibrary::GetServerTimeSeconds(this);
	const float NightAlpha = GetNightAlpha();

	TMap<int32, TArray<UASVisionSourceComponent*>> SourcesByTeam;
	TMap<const UASVisionSourceComponent*, FName> SourceBushIds;
	for (UASVisionSourceComponent* Source : Subsystem->GetVisionSources())
	{
		if (Source->IsProvidingVision())
		{
			SourcesByTeam.FindOrAdd(Source->GetTeamId()).Add(Source);
			const AActor* SourceActor = Source->GetOwner();
			SourceBushIds.Add(Source, SourceActor ? Subsystem->FindBushIdAtLocation(SourceActor->GetActorLocation()) : NAME_None);
		}
	}

	const AASGameMode* GameMode = World->GetAuthGameMode<AASGameMode>();
	for (UASVisibilityComponent* Target : Subsystem->GetVisibilityTargets())
	{
		// 보스는 지도에서 항상 보스 아이콘으로 그린다.
		if (const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Target->GetOwner());
			GameMode && Monster && Target->GetMarkerType() != EASMapMarkerType::Boss && GameMode->IsActiveBoss(Monster))
		{
			Target->SetMarkerType(EASMapMarkerType::Boss);
		}

		if (IsDebugMapRevealed() || Target->IsAlwaysVisible())
		{
			Target->ServerSetVisibleTeamMask(0xFF);
			continue;
		}

		TOptional<FName> TargetBush;
		uint8 Mask = 0;
		for (const TPair<int32, TArray<UASVisionSourceComponent*>>& Team : SourcesByTeam)
		{
			if (Team.Key < 0 || Team.Key > 7)
			{
				continue;
			}

			for (const UASVisionSourceComponent* Source : Team.Value)
			{
				if (Source->GetOwner() == Target->GetOwner()
					|| CanSourceSeeTarget(Source, Target, SourceBushIds.FindChecked(Source), TargetBush, Now, bWallOcclusion, NightAlpha))
				{
					Mask |= static_cast<uint8>(1 << Team.Key);
					break;
				}
			}
		}

		Target->ServerSetVisibleTeamMask(Mask);
	}
}

ECollisionChannel AASFogOfWarManager::GetVisionWallChannel() const
{
	return VisionDefinition ? VisionDefinition->Settings.VisionWallChannel : FASVisionSettings().VisionWallChannel;
}

bool AASFogOfWarManager::IsBlockedByWall(const FVector& From, const FVector& To, const AActor* IgnoreA, const AActor* IgnoreB) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASFogOfWarVisibility), false);
	Params.AddIgnoredActor(IgnoreA);
	Params.AddIgnoredActor(IgnoreB);
	return GetWorld()->LineTraceTestByChannel(From, To, GetVisionWallChannel(), Params);
}

FVector AASFogOfWarManager::GetTraceLocation(const AActor* Actor) const
{
	const float Offset = VisionDefinition ? VisionDefinition->Settings.TraceHeightOffset : FASVisionSettings().TraceHeightOffset;
	return Actor ? Actor->GetActorLocation() + FVector(0.0, 0.0, Offset) : FVector::ZeroVector;
}

bool AASFogOfWarManager::TraceVisionWall(FHitResult& Hit, const FVector& From, const FVector& To, const AActor* IgnoreActor) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ASFogOfWarLocalMask), false, IgnoreActor);
	return GetWorld()->LineTraceSingleByChannel(Hit, From, To, GetVisionWallChannel(), Params);
}
