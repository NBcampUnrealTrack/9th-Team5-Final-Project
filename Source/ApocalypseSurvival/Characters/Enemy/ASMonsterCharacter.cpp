#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Performance/ASActorMonsterTickSubsystem.h"

#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/Components/ASMonsterHitPresentationComponent.h"
#include "Characters/Enemy/Components/ASBossHitFeelComponent.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASArmoredSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Characters/Enemy/Data/ASVenomSpiderPatternSet.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Framework/ASGameState.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Enemy/UI/ASMonsterHealthBarWidget.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Team/ASTeamTypes.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "GameplayEffectTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/WidgetComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Core/Rewards/ASExperienceShare.h"
#include "Items/Loot/ASMonsterDropSubsystem.h"
#include "Quests/ASQuestEventLibrary.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Combat/ASElementStatusEffects.h"
#include "Kismet/GameplayStatics.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Audio/ASMonsterCameraShakeLibrary.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NavMesh/RecastNavMesh.h"
#include "Net/UnrealNetwork.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

AASMonsterCharacter::AASMonsterCharacter()
{
    bReplicates = true;
    SetReplicateMovement(true);
    SetNetUpdateFrequency(30.0f);
    SetMinNetUpdateFrequency(10.0f);
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    AIControllerClass = AASMonsterAIController::StaticClass();
    TeamId = ASTeam::Monster();
    OwnedAbilitySystemComponent = CreateDefaultSubobject<UASAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
    OwnedAbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Minimal);
    OwnedHealthAttributeSet = CreateDefaultSubobject<UASHealthAttributeSet>(TEXT("HealthAttributeSet"));
    OwnedCombatAttributeSet = CreateDefaultSubobject<UASCombatAttributeSet>(TEXT("CombatAttributeSet"));

    TargetingComponent = CreateDefaultSubobject<UASMonsterTargetingComponent>(TEXT("TargetingComponent"));
    CombatComponent = CreateDefaultSubobject<UASMonsterCombatComponent>(TEXT("CombatComponent"));
    HitPresentationComponent = CreateDefaultSubobject<UASMonsterHitPresentationComponent>(TEXT("HitPresentationComponent"));
    BossHitFeelComponent = CreateDefaultSubobject<UASBossHitFeelComponent>(TEXT("BossHitFeelComponent"));

    bUseControllerRotationYaw = false;
    UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
    MovementComponent->GetNavAgentPropertiesRef().SetPreferredNavData(ARecastNavMesh::StaticClass());
    MovementComponent->bOrientRotationToMovement = true;
    MovementComponent->bUseRVOAvoidance = true;
    MovementComponent->AvoidanceConsiderationRadius = 200.0f;
}

UAbilitySystemComponent* AASMonsterCharacter::GetAbilitySystemComponent() const
{
    return OwnedAbilitySystemComponent;
}

void AASMonsterCharacter::SetMonsterMeshShadowEnabled(const bool bEnabled)
{
    if (HasAuthority())
    {
        MulticastSetMonsterMeshShadowEnabled(bEnabled);
    }
}

void AASMonsterCharacter::MulticastSetMonsterMeshShadowEnabled_Implementation(const bool bEnabled)
{
    if (USkeletalMeshComponent* MeshComponent = GetMesh())
    {
        MeshComponent->SetCastShadow(bEnabled);
    }
}

void AASMonsterCharacter::SendMonsterAudioCue(const FGameplayTag& Tag, const EASMonsterAudioCueKind Kind,
    const FVector& Location, const float Magnitude, const int32 Index)
{
    if (HasAuthority() && (UASMonsterAudioDirector::HasActorCue(this, Tag)
        || UASMonsterCameraShakeLibrary::HasActorCameraShake(this, Tag)))
    {
        MulticastPlayMonsterAudioCue(Tag, Kind, Location, Magnitude, Index);
    }
}

void AASMonsterCharacter::MulticastPlayMonsterAudioCue_Implementation(const FGameplayTag Tag,
    const EASMonsterAudioCueKind Kind, const FVector_NetQuantize Location, const float Magnitude, const int32 Index)
{
    UASMonsterCameraShakeLibrary::TryPlay(this, Tag, Location, Index, ASMonsterCameraShake::IsStartCue(Tag, Kind));
    UASMonsterAudioDirector::HandleActorCue(this, Tag, Kind, Location, Magnitude, Index);
}

void AASMonsterCharacter::MulticastExecuteMonsterCueUntil_Implementation(const FGameplayTag Tag,
    const FGameplayCueParameters& Parameters, const double EndServerTime)
{
    if (GetNetMode() == NM_DedicatedServer || !OwnedAbilitySystemComponent)
    {
        return;
    }

    const double Remaining = EndServerTime - UASVisionFunctionLibrary::GetServerTimeSeconds(this);
    if (Remaining > 0.0 && Parameters.RawMagnitude > 0.0f)
    {
        FGameplayCueParameters TimedParameters = Parameters;
        TimedParameters.RawMagnitude = FMath::Min(static_cast<float>(Remaining), Parameters.RawMagnitude);
        OwnedAbilitySystemComponent->InvokeGameplayCueEvent(Tag, EGameplayCueEvent::Executed, TimedParameters);
    }
}

void AASMonsterCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(AASMonsterCharacter, MonsterDisplayName);
}

void AASMonsterCharacter::SetBossIntroPending(const bool bPending)
{
    if (!HasAuthority() || bBossIntroPending == bPending)
    {
       return;
    }

    bBossIntroPending = bPending;
    const FGameplayTagContainer AttackTags(ASGameplayTags::Ability_Monster_Attack);
    if (bPending)
    {
       OwnedAbilitySystemComponent->BlockAbilitiesWithTags(AttackTags);
    }
    else
    {
       OwnedAbilitySystemComponent->UnBlockAbilitiesWithTags(AttackTags);
       if (AASMonsterAIController* AIController = Cast<AASMonsterAIController>(GetController()))
       {
          AIController->TryStartAI();
       }
    }
}

void AASMonsterCharacter::BeginPlay()
{
    Super::BeginPlay();

    if (HitPresentationComponent)
    {
       HitPresentationComponent->Initialize(
          GetMesh(),
          MonsterDefinition ? MonsterDefinition->HitPresentation : FASMonsterHitPresentationDefinition());
    }

    InitAbilitySystem(OwnedAbilitySystemComponent, this);

    if (UASCombatTargetSubsystem* CombatTargets = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>())
    {
       CombatTargets->RegisterPhysicsAssetTarget(*this);
    }

    if (HasAuthority())
    {
       ApplyMonsterDefinition();
       ForceNetUpdate();

       bMonsterInitialized = true;
       OnMonsterInitialized.Broadcast();
    }

    bHealthBarEnabled = MonsterDefinition && MonsterDefinition->bUseWorldHealthBar;
    bHealthBarVisibleRequested = MonsterDefinition && MonsterDefinition->bHealthBarInitiallyVisible;
    ApplyHealthBarState();
    if (HasAuthority())
    {
       if (UASActorMonsterTickSubsystem* DistanceTicks = GetWorld()->GetSubsystem<UASActorMonsterTickSubsystem>())
       {
          DistanceTicks->RegisterMonster(*this);
       }
    }
}

void AASMonsterCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
       if (UASActorMonsterTickSubsystem* DistanceTicks = World->GetSubsystem<UASActorMonsterTickSubsystem>())
       {
          DistanceTicks->UnregisterMonster(*this);
       }

       World->GetTimerManager().ClearTimer(FinalBossPurgeTimerHandle);
       if (UASCombatTargetSubsystem* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>())
       {
          CombatTargets->UnregisterPhysicsAssetTarget(*this);
       }
    }

    if (HitPresentationComponent)
    {
       HitPresentationComponent->ShutdownPresentation();
    }

    if (BossHitFeelComponent)
    {
       BossHitFeelComponent->ShutdownHitFeel();
    }

    ReleaseHealthBar();
    UnbindEliteAttackAnimationTagDelegate();
    UnbindTargetedAttackTagDelegate();
    SetTargetedAttackMaterialTint(false);
    UnbindHealthDelegate();
    UnbindDamageEffectDelegate();

    Super::EndPlay(EndPlayReason);
}

void AASMonsterCharacter::SetHealthBarEnabled(bool bEnabled)
{
    if (bHealthBarEnabled == bEnabled)
    {
       return;
    }

    bHealthBarEnabled = bEnabled;
    ApplyHealthBarState();
}

bool AASMonsterCharacter::IsHealthBarVisible() const
{
    return bHealthBarEnabled
       && bHealthBarVisibleRequested
       && IsValid(HealthBarComponent)
       && HealthBarComponent->IsVisible();
}

void AASMonsterCharacter::SetHealthBarVisible(bool bVisible)
{
    if (bHealthBarVisibleRequested == bVisible)
    {
       return;
    }

    bHealthBarVisibleRequested = bVisible;
    ApplyHealthBarState();
}

void AASMonsterCharacter::ApplyHealthBarState()
{
    if (GetNetMode() == NM_DedicatedServer)
    {
       return;
    }

    if (!bHealthBarEnabled)
    {
       ReleaseHealthBar();
       return;
    }

    if (!bHealthBarVisibleRequested)
    {
       UnbindHealthBarFromCameraZoom();
       if (IsValid(HealthBarWidget))
       {
          HealthBarWidget->SetHealthSource(nullptr);
       }

       if (IsValid(HealthBarComponent))
       {
          HealthBarComponent->SetComponentTickEnabled(false);
          HealthBarComponent->SetHiddenInGame(true);
          HealthBarComponent->SetVisibility(false);
       }
       return;
    }

    CreateHealthBarIfNeeded();
    if (!IsValid(HealthBarComponent))
    {
       return;
    }

    HealthBarComponent->SetHiddenInGame(false);
    HealthBarComponent->SetVisibility(true);
    HealthBarComponent->SetComponentTickEnabled(true);
    if (IsValid(HealthBarWidget))
    {
       HealthBarWidget->SetHealthSource(this);
    }
    BindHealthBarToCameraZoom();

    // 안개에 가려진 몬스터의 새 체력바도 숨김 규칙을 따르게 한다.
    if (UASVisibilityComponent* Visibility = FindComponentByClass<UASVisibilityComponent>())
    {
       Visibility->RefreshLocalPresentation();
    }
}

void AASMonsterCharacter::CreateHealthBarIfNeeded()
{
    if (IsValid(HealthBarComponent) || !MonsterDefinition)
    {
       return;
    }

    TSubclassOf<UASMonsterHealthBarWidget> WidgetClass = MonsterDefinition->HealthBarWidgetClass;
    if (!WidgetClass)
    {
       WidgetClass = UASMonsterHealthBarWidget::StaticClass();
    }

    HealthBarComponent = NewObject<UWidgetComponent>(this);
    if (!IsValid(HealthBarComponent))
    {
       return;
    }

    AddInstanceComponent(HealthBarComponent);
    HealthBarComponent->SetupAttachment(GetRootComponent());
    HealthBarComponent->SetRelativeLocation(MonsterDefinition->HealthBarOffset);
    HealthBarComponent->SetWidgetSpace(EWidgetSpace::Screen);
    HealthBarComponent->SetDrawSize(FIntPoint(
       FMath::RoundToInt(MonsterDefinition->HealthBarDrawSize.X),
       FMath::RoundToInt(MonsterDefinition->HealthBarDrawSize.Y)));
    HealthBarComponent->SetDrawAtDesiredSize(true);
    HealthBarComponent->SetPivot(FVector2D(0.5f, 1.0f));
    HealthBarComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    HealthBarComponent->SetGenerateOverlapEvents(false);
    HealthBarComponent->SetTickWhenOffscreen(false);
    HealthBarComponent->SetWidgetClass(WidgetClass);
    HealthBarComponent->RegisterComponent();
    HealthBarComponent->InitWidget();

    HealthBarWidget = Cast<UASMonsterHealthBarWidget>(HealthBarComponent->GetWidget());
}

void AASMonsterCharacter::ReleaseHealthBar()
{
    UnbindHealthBarFromCameraZoom();

    if (IsValid(HealthBarWidget))
    {
       HealthBarWidget->SetHealthSource(nullptr);
    }
    HealthBarWidget = nullptr;

    if (IsValid(HealthBarComponent))
    {
       HealthBarComponent->SetWidget(nullptr);
       HealthBarComponent->DestroyComponent();
    }
    HealthBarComponent = nullptr;
}

void AASMonsterCharacter::BindHealthBarToCameraZoom()
{
    UnbindHealthBarFromCameraZoom();
    if (!IsValid(HealthBarWidget) || !MonsterDefinition)
    {
       return;
    }

    AASPlayerCameraManager* CameraManager = Cast<AASPlayerCameraManager>(
       UGameplayStatics::GetPlayerCameraManager(this, 0));
    if (!IsValid(CameraManager))
    {
       HandleCameraZoomChanged(0.0f);
       return;
    }

    BoundCameraManager = CameraManager;
    CameraZoomChangedHandle = CameraManager->OnCameraZoomChanged.AddUObject(
       this, &AASMonsterCharacter::HandleCameraZoomChanged);
    HandleCameraZoomChanged(CameraManager->GetZoomAlpha());
}

void AASMonsterCharacter::UnbindHealthBarFromCameraZoom()
{
    if (BoundCameraManager.IsValid() && CameraZoomChangedHandle.IsValid())
    {
       BoundCameraManager->OnCameraZoomChanged.Remove(CameraZoomChangedHandle);
    }

    BoundCameraManager.Reset();
    CameraZoomChangedHandle.Reset();
}

void AASMonsterCharacter::HandleCameraZoomChanged(const float ZoomAlpha)
{
    if (!IsValid(HealthBarWidget) || !MonsterDefinition)
    {
       return;
    }

    const float HealthBarScale = MonsterDefinition->bScaleHealthBarWithCameraZoom
       ? FMath::Lerp(
          MonsterDefinition->HealthBarScaleAtMinZoomDistance,
          MonsterDefinition->HealthBarScaleAtMaxZoomDistance,
          FMath::Clamp(ZoomAlpha, 0.0f, 1.0f))
       : 1.0f;

    HealthBarWidget->SetRenderTransformPivot(FVector2D(0.5f, 1.0f));
    HealthBarWidget->SetRenderScale(FVector2D(HealthBarScale));
}

void AASMonsterCharacter::OnAbilitySystemInitialized()
{
    Super::OnAbilitySystemInitialized();

    UnbindHealthDelegate();
    HealthChangedHandle = OwnedAbilitySystemComponent
       ->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
       .AddUObject(this, &AASMonsterCharacter::HandleHealthChanged);

    UnbindDamageEffectDelegate();
    DamageEffectAppliedHandle = OwnedAbilitySystemComponent->OnGameplayEffectAppliedDelegateToSelf
       .AddUObject(this, &AASMonsterCharacter::HandleGameplayEffectApplied);

    UnbindTargetedAttackTagDelegate();
    TargetedAttackTagChangedHandle = OwnedAbilitySystemComponent
       ->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_TargetedAttacking, EGameplayTagEventType::NewOrRemoved)
       .AddUObject(this, &AASMonsterCharacter::HandleTargetedAttackTagChanged);
    SetTargetedAttackMaterialTint(OwnedAbilitySystemComponent
       ->HasMatchingGameplayTag(ASGameplayTags::State_Monster_TargetedAttacking));

    UnbindEliteAttackAnimationTagDelegate();
    if (HasAuthority() && IsEliteSpider())
    {
       EliteAttackAnimationTagChangedHandle = OwnedAbilitySystemComponent
          ->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_Attacking, EGameplayTagEventType::NewOrRemoved)
          .AddUObject(this, &AASMonsterCharacter::HandleEliteAttackTagChanged);
       SetEliteAttackAnimationPolicy(OwnedAbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Attacking));
    }
}

void AASMonsterCharacter::UnbindEliteAttackAnimationTagDelegate()
{
    if (EliteAttackAnimationTagChangedHandle.IsValid())
    {
       if (IsValid(OwnedAbilitySystemComponent))
       {
          OwnedAbilitySystemComponent
             ->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_Attacking, EGameplayTagEventType::NewOrRemoved)
             .Remove(EliteAttackAnimationTagChangedHandle);
       }
       EliteAttackAnimationTagChangedHandle.Reset();
    }
    SetEliteAttackAnimationPolicy(false);
}

void AASMonsterCharacter::HandleEliteAttackTagChanged(const FGameplayTag, const int32 NewCount)
{
    SetEliteAttackAnimationPolicy(NewCount > 0);
}

void AASMonsterCharacter::SetEliteAttackAnimationPolicy(const bool bAttacking)
{
    if (bAttacking == EliteIdleAnimationTickOption.IsSet())
    {
       return;
    }

    USkeletalMeshComponent* MeshComponent = GetMesh();
    if (bAttacking)
    {
       if (IsValid(MeshComponent))
       {
          EliteIdleAnimationTickOption = MeshComponent->VisibilityBasedAnimTickOption;
          bEliteIdleUpdateRateOptimizations = MeshComponent->bEnableUpdateRateOptimizations;
          // 서버 공격 노티파이와 소켓 판정에는 시야와 관계없이 현재 포즈가 필요하다.
          MeshComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
          MeshComponent->bEnableUpdateRateOptimizations = false;
       }
       return;
    }

    if (IsValid(MeshComponent))
    {
       MeshComponent->VisibilityBasedAnimTickOption = EliteIdleAnimationTickOption.GetValue();
       MeshComponent->bEnableUpdateRateOptimizations = bEliteIdleUpdateRateOptimizations;
    }
    EliteIdleAnimationTickOption.Reset();
}

void AASMonsterCharacter::UnbindTargetedAttackTagDelegate()
{
    if (IsValid(OwnedAbilitySystemComponent) && TargetedAttackTagChangedHandle.IsValid())
    {
       OwnedAbilitySystemComponent
          ->RegisterGameplayTagEvent(ASGameplayTags::State_Monster_TargetedAttacking, EGameplayTagEventType::NewOrRemoved)
          .Remove(TargetedAttackTagChangedHandle);
    }

    TargetedAttackTagChangedHandle.Reset();
}

void AASMonsterCharacter::HandleTargetedAttackTagChanged(const FGameplayTag Tag, const int32 NewCount)
{
    SetTargetedAttackMaterialTint(NewCount > 0);
}

void AASMonsterCharacter::SetTargetedAttackMaterialTint(const bool bActive)
{
    if (bTargetedAttackTintActive == bActive)
    {
       return;
    }

    USkeletalMeshComponent* MeshComponent = GetMesh();
    if (!IsValid(MeshComponent))
    {
       return;
    }

    UASVisibilityComponent* Visibility = FindComponentByClass<UASVisibilityComponent>();

    if (!bActive)
    {
       for (int32 MaterialIndex = 0; MaterialIndex < TargetedAttackOriginalMaterials.Num(); ++MaterialIndex)
       {
          if (TargetedAttackMaterialInstances.IsValidIndex(MaterialIndex)
             && MeshComponent->GetMaterial(MaterialIndex) == TargetedAttackMaterialInstances[MaterialIndex])
          {
             MeshComponent->SetMaterial(MaterialIndex, TargetedAttackOriginalMaterials[MaterialIndex]);
          }
       }

       TargetedAttackOriginalMaterials.Reset();
       TargetedAttackMaterialInstances.Reset();
       bTargetedAttackTintActive = false;
       if (Visibility)
       {
          Visibility->RefreshLocalPresentation();
       }
       return;
    }

    const int32 MaterialCount = MeshComponent->GetNumMaterials();
    if (MaterialCount <= 0)
    {
       return;
    }

    TargetedAttackOriginalMaterials.SetNum(MaterialCount);
    TargetedAttackMaterialInstances.SetNum(MaterialCount);
    for (int32 MaterialIndex = 0; MaterialIndex < MaterialCount; ++MaterialIndex)
    {
       UMaterialInterface* OriginalMaterial = MeshComponent->GetMaterial(MaterialIndex);
       TargetedAttackOriginalMaterials[MaterialIndex] = OriginalMaterial;
       if (!IsValid(OriginalMaterial))
       {
          continue;
       }

       UMaterialInstanceDynamic* OriginalDynamic = Cast<UMaterialInstanceDynamic>(OriginalMaterial);
       UMaterialInterface* ParentMaterial = OriginalDynamic ? OriginalDynamic->Parent.Get() : OriginalMaterial;
       UMaterialInstanceDynamic* DynamicMaterial = UMaterialInstanceDynamic::Create(ParentMaterial, this);
       if (!IsValid(DynamicMaterial))
       {
          continue;
       }

       if (OriginalDynamic)
       {
          DynamicMaterial->CopyParameterOverrides(OriginalDynamic);
       }
       DynamicMaterial->SetVectorParameterValue(TargetedAttackTintParameter, TargetedAttackTintColor);
       MeshComponent->SetMaterial(MaterialIndex, DynamicMaterial);
       TargetedAttackMaterialInstances[MaterialIndex] = DynamicMaterial;
    }

    bTargetedAttackTintActive = true;
    if (Visibility)
    {
       Visibility->RefreshLocalPresentation();
    }
}

bool AASMonsterCharacter::IsDead() const
{
    return IsValid(OwnedAbilitySystemComponent) && OwnedAbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_Dead);
}

bool AASMonsterCharacter::IsEliteSpider() const
{
    const UASMonsterPatternSet* PatternSet = MonsterDefinition ? MonsterDefinition->PatternSet.Get() : nullptr;
    return PatternSet && (PatternSet->IsA<UASArmoredSpiderPatternSet>() || PatternSet->IsA<UASVenomSpiderPatternSet>());
}

bool AASMonsterCharacter::IsHitReacting() const
{
    return IsValid(OwnedAbilitySystemComponent) && OwnedAbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_Monster_HitReact);
}

void AASMonsterCharacter::ConfigureSpawnHome(const FVector& InLocation, float InLeashRadius,
    float InReturnAcceptanceRadius, float InReturnHealthPercentPerSecond, float InDayDetectionRadius,
    float InDayLoseTargetRadius, float InReturnMoveSpeedMultiplier)
{
    bHasSpawnHome = true;
    SpawnHomeLocation = InLocation;
    SpawnLeashRadius = FMath::Max(0.0f, InLeashRadius);
    ReturnAcceptanceRadius = FMath::Max(1.0f, InReturnAcceptanceRadius);
    ReturnHealthPercentPerSecond = FMath::Max(0.0f, InReturnHealthPercentPerSecond);
    DayDetectionRadius = FMath::Max(0.0f, InDayDetectionRadius);
    DayLoseTargetRadius = FMath::Max(DayDetectionRadius, InDayLoseTargetRadius);
    ReturnMoveSpeedMultiplier = FMath::Max(1.0f, InReturnMoveSpeedMultiplier);
}

bool AASMonsterCharacter::IsOutsideSpawnLeash() const
{
    return bHasSpawnHome && SpawnLeashRadius > 0.0f
       && FVector::Dist2D(GetActorLocation(), SpawnHomeLocation) > SpawnLeashRadius;
}

void AASMonsterCharacter::TrackCampInteraction()
{
    bTrackCampInteraction = true;
    TargetingComponent->OnTargetChangedNative.AddWeakLambda(this, [this](AActor*, AActor* Target)
    {
       if (IsValid(Target))
       {
          bHasCampInteraction = true;
       }
    });
}

void AASMonsterCharacter::SetFaceControllerFocus(bool bFaceControllerFocus)
{
    if (!HasAuthority())
    {
       return;
    }

    UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	if (bManagedCombatFacingEnabled)
	{
		MovementComponent->bUseControllerDesiredRotation = false;
		return;
	}
    MovementComponent->bOrientRotationToMovement = !bFaceControllerFocus;
    MovementComponent->bUseControllerDesiredRotation = bFaceControllerFocus;
}

void AASMonsterCharacter::SetManagedCombatFacingEnabled(const bool bEnabled)
{
	if (!HasAuthority() || bManagedCombatFacingEnabled == bEnabled)
	{
		return;
	}

	UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
	if (!MovementComponent)
	{
		return;
	}

	bManagedCombatFacingEnabled = bEnabled;
	if (bEnabled)
	{
		SavedManagedFacingRotationRate = MovementComponent->RotationRate;
		MovementComponent->bOrientRotationToMovement = false;
		MovementComponent->bUseControllerDesiredRotation = false;
	}
	else
	{
		MovementComponent->RotationRate = SavedManagedFacingRotationRate;
		MovementComponent->bOrientRotationToMovement = true;
		MovementComponent->bUseControllerDesiredRotation = false;
	}
}

void AASMonsterCharacter::SetManagedCombatFacingMovementMode(const bool bOrientToMovement,
	const float MovingTurnRate)
{
	if (!HasAuthority() || !bManagedCombatFacingEnabled)
	{
		return;
	}

	if (UCharacterMovementComponent* MovementComponent = GetCharacterMovement())
	{
		MovementComponent->bUseControllerDesiredRotation = false;
		MovementComponent->bOrientRotationToMovement = bOrientToMovement;
		MovementComponent->RotationRate.Yaw = bOrientToMovement
			? FMath::Max(1.0f, MovingTurnRate)
			: SavedManagedFacingRotationRate.Yaw;
	}
}

void AASMonsterCharacter::ApplyManagedCombatFacingYaw(const float DesiredYaw,
	const float SignedYawSpeed, const float DeltaSeconds)
{
	if (!HasAuthority() || !bManagedCombatFacingEnabled
		|| FMath::IsNearlyZero(SignedYawSpeed) || DeltaSeconds <= 0.0f)
	{
		return;
	}

	FRotator NewRotation = GetActorRotation();
	const float RemainingYaw = FMath::FindDeltaAngleDegrees(NewRotation.Yaw, DesiredYaw);
	float YawStep = SignedYawSpeed * DeltaSeconds;
	if (FMath::Sign(YawStep) == FMath::Sign(RemainingYaw)
		&& FMath::Abs(YawStep) > FMath::Abs(RemainingYaw))
	{
		YawStep = RemainingYaw;
	}

	NewRotation.Yaw = FRotator::NormalizeAxis(NewRotation.Yaw + YawStep);
	NewRotation.Pitch = 0.0f;
	NewRotation.Roll = 0.0f;
	SetActorRotation(NewRotation);
}

void AASMonsterCharacter::RotateTowardFacing(const FVector& DesiredFacing, const float DegreesPerSecond)
{
    if (!HasAuthority() || DesiredFacing.IsNearlyZero())
    {
        return;
    }

    const UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    FRotator DesiredRotation = DesiredFacing.GetSafeNormal2D().Rotation();
    DesiredRotation.Pitch = 0.0f;
    DesiredRotation.Roll = 0.0f;

    const FRotator NewRotation = FMath::RInterpConstantTo(
        GetActorRotation(), DesiredRotation, World->GetDeltaSeconds(), FMath::Max(0.0f, DegreesPerSecond));
    SetActorRotation(NewRotation);
}

void AASMonsterCharacter::NotifyDamagedBy(AActor* InstigatorActor)
{
    if (!HasAuthority() || IsDead() || !IsValid(InstigatorActor))
    {
       return;
    }

    const float DirectHitAggro = MonsterDefinition ? MonsterDefinition->DirectHitAggro : 100.0f;
    NotifyAllyDamagedBy(InstigatorActor, DirectHitAggro);

    const float AssistRadius = MonsterDefinition ? MonsterDefinition->AssistAggroRadius : 0.0f;
    if (AssistRadius <= 0.0f || !GetWorld())
    {
       return;
    }

    const float AssistRadiusSquared = FMath::Square(AssistRadius);
    for (TActorIterator<AASMonsterCharacter> It(GetWorld()); It; ++It)
    {
       AASMonsterCharacter* NearbyMonster = *It;
       if (!IsValid(NearbyMonster) || NearbyMonster == this || NearbyMonster->IsDead()
          || FVector::DistSquared2D(GetActorLocation(), NearbyMonster->GetActorLocation()) > AssistRadiusSquared)
       {
          continue;
       }

       NearbyMonster->NotifyAllyDamagedBy(InstigatorActor, DirectHitAggro);
    }
}

void AASMonsterCharacter::NotifyAllyDamagedBy(AActor* InstigatorActor, float AggroAmount)
{
    if (!HasAuthority() || IsDead() || !IsValid(InstigatorActor))
    {
       return;
    }

    if (AASMonsterAIController* AIController = Cast<AASMonsterAIController>(GetController()))
    {
       AIController->NotifyMonsterDamaged(InstigatorActor, AggroAmount);
    }
}

void AASMonsterCharacter::ApplyMonsterDefinition()
{
    if (!MonsterDefinition)
    {
       return;
    }

    MonsterDisplayName = MonsterDefinition->DisplayName;
    OnRep_MonsterDisplayName();

    const FASMonsterInitialAttributes& InitialAttributes = MonsterDefinition->InitialAttributes;
    float MaxHealth = InitialAttributes.MaxHealth;
    float MoveSpeed = InitialAttributes.MoveSpeed;
    float AttackPower = InitialAttributes.AttackPower;
    if (const UASMonsterStatDefinition* StatDefinition = MonsterDefinition->StatDefinition)
    {
       FASMonsterStatResolveContext StatContext;
       if (const AASGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr)
       {
          StatContext.Round = FMath::Max(1, GameState->GetCurrentDay());
          StatContext.Difficulty = GameState->GetMonsterStatDifficulty();
       }

       const FASResolvedMonsterStats ResolvedStats = FASMonsterStatResolver::Resolve(*StatDefinition, StatContext);
       MaxHealth = ResolvedStats.GetValue(ASMonsterStatTags::MaxHealth, MaxHealth);
       MoveSpeed = ResolvedStats.GetValue(ASMonsterStatTags::MoveSpeed, MoveSpeed);
       AttackPower = ResolvedStats.GetValue(ASMonsterStatTags::AttackPower, AttackPower);
    }

    if (const UASMonsterPatternSet* PatternSet = MonsterDefinition->PatternSet)
    {
       MoveSpeed *= FMath::Max(0.01f, PatternSet->Behavior.MoveSpeedMultiplier);
    }

    OwnedHealthAttributeSet->InitMaxHealth(MaxHealth);
    OwnedHealthAttributeSet->InitHealth(MaxHealth);
    OwnedCombatAttributeSet->InitMoveSpeed(MoveSpeed);
    OwnedCombatAttributeSet->InitAttackPower(AttackPower);
    GetCharacterMovement()->MaxWalkSpeed = MoveSpeed;

    CombatComponent->Configure(MonsterDefinition->AttackRange, MonsterDefinition->AttackAbilityTag);
    TargetingComponent->Configure(MonsterDefinition->DetectionRadius, MonsterDefinition->LoseTargetRadius,
       MonsterDefinition->AggroDecayPerSecond);
    if (MonsterDefinition->GrantedAbilities.IsEmpty() && !MonsterDefinition->PatternSet && MonsterDefinition->AttackPatterns.IsEmpty())
    {
       UE_LOG(LogTemp, Warning, TEXT("[Monster] %s has no GrantedAbilities or attack patterns. Configure an attack in its Definition."),
          *GetNameSafe(MonsterDefinition));
    }

    for (const TSubclassOf<UGameplayAbility>& AbilityClass : MonsterDefinition->GrantedAbilities)
    {
       if (AbilityClass)
       {
          OwnedAbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(AbilityClass, 1));
       }
    }

    FASResolvedMonsterPatternSet ResolvedPatternSet;
    TArray<FASMonsterPatternEntry> ResolvedPatterns;
    EASMonsterPatternSelectionPolicy SelectionPolicy = EASMonsterPatternSelectionPolicy::WeightedRandom;
    float InterPatternDelay = 0.4f;
    const bool bHasResolvedPatternSet = MonsterDefinition->PatternSet
        && MonsterDefinition->PatternSet->ResolvePatternSet(ResolvedPatternSet);
    if (bHasResolvedPatternSet)
    {
       ResolvedPatterns = ResolvedPatternSet.PatternEntries;
       SelectionPolicy = ResolvedPatternSet.SelectionPolicy;
       InterPatternDelay = ResolvedPatternSet.InterPatternDelay;
    }
    else
    {
       if (MonsterDefinition->PatternSet)
       {
          UE_LOG(LogTemp, Error, TEXT("[Monster] %s failed to resolve PatternSet %s. Legacy AttackPatterns is used for compatibility."),
             *GetNameSafe(MonsterDefinition), *GetNameSafe(MonsterDefinition->PatternSet));
       }

       ResolvedPatterns.Reserve(MonsterDefinition->AttackPatterns.Num());
       for (const FASMonsterAttackPattern& LegacyPattern : MonsterDefinition->AttackPatterns)
       {
          FASMonsterPatternEntry& Pattern = ResolvedPatterns.AddDefaulted_GetRef();
          Pattern.PatternId = LegacyPattern.PatternId;
          Pattern.AbilityClass = LegacyPattern.AbilityClass;
          Pattern.MinRange = LegacyPattern.MinRange;
          Pattern.MaxRange = LegacyPattern.MaxRange;
          Pattern.MaxGuaranteedTargetSurfaceDistance = LegacyPattern.MaxGuaranteedTargetSurfaceDistance;
          Pattern.SelectionWeight = LegacyPattern.SelectionWeight;
          Pattern.Cooldown = LegacyPattern.Cooldown;
          Pattern.bCanStartDuringInterPatternDelay = LegacyPattern.bCanStartDuringInterPatternDelay;
          Pattern.MinOwnerHealthPercent = LegacyPattern.MinOwnerHealthPercent;
          Pattern.MaxOwnerHealthPercent = LegacyPattern.MaxOwnerHealthPercent;
       }
    }

    TArray<FGameplayAbilitySpecHandle> PatternAbilityHandles;
    PatternAbilityHandles.Reserve(ResolvedPatterns.Num());
    for (const FASMonsterPatternEntry& Pattern : ResolvedPatterns)
    {
       if (!Pattern.bEnabled || !Pattern.PatternId.IsValid() || !Pattern.AbilityClass)
       {
          if (Pattern.bEnabled)
          {
             UE_LOG(LogTemp, Warning, TEXT("[Monster] %s has an invalid resolved attack pattern. PatternId and AbilityClass are required."),
             *GetNameSafe(MonsterDefinition));
          }
          PatternAbilityHandles.Add(FGameplayAbilitySpecHandle());
          continue;
       }

       FGameplayAbilitySpec PatternSpec(Pattern.AbilityClass, 1);
       PatternSpec.GetDynamicSpecSourceTags().AddTag(Pattern.PatternId);
       PatternAbilityHandles.Add(OwnedAbilitySystemComponent->GiveAbility(PatternSpec));
    }

    if (bHasResolvedPatternSet)
    {
       // PatternSet으로 이관된 몬스터는 Deprecated AttackPatterns의 Telegraph 설정을 런타임에 남기지 않는다.
       const TArray<FASMonsterAttackPattern> NoLegacyTelegraphPatterns;
       CombatComponent->ConfigureLegacyTelegraphPatterns(NoLegacyTelegraphPatterns);
    }
    else
    {
       CombatComponent->ConfigureLegacyTelegraphPatterns(MonsterDefinition->AttackPatterns);
    }
    CombatComponent->ConfigurePatterns(ResolvedPatterns, PatternAbilityHandles, SelectionPolicy);
    CombatComponent->SetInterPatternDelay(InterPatternDelay);
    CombatComponent->SetPatternBehavior(MonsterDefinition->PatternSet ? MonsterDefinition->PatternSet->Behavior : FASMonsterPatternBehavior());
}

void AASMonsterCharacter::OnRep_MonsterDisplayName()
{
    OnMonsterDisplayNameChanged.Broadcast(MonsterDisplayName);
}

void AASMonsterCharacter::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
    if (bTrackCampInteraction && bMonsterInitialized && Data.NewValue < Data.OldValue)
    {
       bHasCampInteraction = true;
    }

    if (Data.NewValue < Data.OldValue && HitPresentationComponent)
    {
       HitPresentationComponent->PlayDamageFlash();
    }

    if (Data.NewValue < Data.OldValue && MonsterDefinition
       && MonsterDefinition->StaggerResistance == EASStaggerResistance::Boss && BossHitFeelComponent)
    {
       if (Data.NewValue > 0.0f && !IsDead())
       {
          BossHitFeelComponent->OnBossDamaged(Data.OldValue - Data.NewValue);
       }
       else
       {
          BossHitFeelComponent->ShutdownHitFeel();
       }
    }

    // Runs on every machine from the replicated health, so no extra RPC. Plays only if the profile has the tag.
    if (Data.NewValue < Data.OldValue && Data.OldValue > 0.0f)
    {
       const FVector AudioLocation = GetActorLocation();
       if (Data.NewValue <= 0.0f)
       {
          UASMonsterCameraShakeLibrary::TryPlay(this, ASMonsterAudioTags::Body_Death, AudioLocation, 0, true);
          UASMonsterAudioDirector::PlayActorCue(this, ASMonsterAudioTags::Body_Death, AudioLocation);
       }
       else
       {
          UASMonsterAudioDirector::PlayActorCue(this, ASMonsterAudioTags::Body_Hit, AudioLocation);
          UASMonsterAudioDirector::PlayActorCue(this, ASMonsterAudioTags::Body_HurtVoice, AudioLocation);
       }
    }

    const FGameplayEffectModCallbackData* EffectData = Data.GEModData;
    if (HasAuthority() && Data.NewValue < Data.OldValue && EffectData
       && EffectData->EvaluatedData.Magnitude < 0.0f && EffectData->EffectSpec.Def
       && !EffectData->EffectSpec.Def->IsA<UASElementBurnEffect>())
    {
       const FGameplayEffectContextHandle& EffectContext = EffectData->EffectSpec.GetContext();
       // 낙뢰처럼 표시를 요청한 환경 피해도 실제로 체력이 감소했을 때만 숫자를 띄운다.
       const bool bEnvironmentalDamageNumber = EffectData->EffectSpec.GetDynamicAssetTags()
          .HasTagExact(ASCombatEvents::EnvironmentalDamageNumber);
       ASCombatEvents::ReportMonsterDamageNumber(EffectContext.GetOriginalInstigator(), *this,
          -EffectData->EvaluatedData.Magnitude, bEnvironmentalDamageNumber);
    }

#if !UE_BUILD_SHIPPING
    const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
    if (GameMode && GameMode->IsActiveBoss(this) && !FMath::IsNearlyEqual(Data.OldValue, Data.NewValue))
    {
       const FGameplayEffectContextHandle Context = EffectData ? EffectData->EffectSpec.GetContext() : FGameplayEffectContextHandle();
       UE_LOG(LogTemp, Log, TEXT("[BossDebug][Health] Boss=%s Old=%.2f New=%.2f Max=%.2f Damage=%.2f Instigator=%s Causer=%s Effect=%s"),
          *GetName(), Data.OldValue, Data.NewValue, OwnedHealthAttributeSet->GetMaxHealth(),
          FMath::Max(0.0f, Data.OldValue - Data.NewValue), *GetNameSafe(Context.GetOriginalInstigator()),
          *GetNameSafe(Context.GetEffectCauser()), *GetNameSafe(EffectData ? EffectData->EffectSpec.Def.Get() : nullptr));
    }
#endif
    if (HasAuthority() && Data.NewValue <= 0.0f)
    {
       QueueDeathHandling();
    }
}

void AASMonsterCharacter::HandleDeath()
{
    bDeathHandlingQueued = false;
    if (OwnedHealthAttributeSet && OwnedHealthAttributeSet->GetHealth() > 0.0f)
    {
       return;
    }

    if (IsDead())
    {
       return;
    }

    if (BossHitFeelComponent)
    {
       BossHitFeelComponent->ShutdownHitFeel();
    }

    OwnedAbilitySystemComponent->AddMinimalReplicationGameplayTag(ASGameplayTags::State_Monster_Dead);
    if (!bFinalBossPurgeDeath)
    {
       // Record quest progress before the final boss can end the run and save the profile.
       const auto* RewardMode = GetWorld()->GetAuthGameMode<AASGameMode>();
       UASRunRewardComponent::ReportMonsterDefeated(GetWorld(), MonsterDefinition, RewardMode && RewardMode->IsActiveBoss(this));
       FASQuestEventLibrary::ReportMonsterDefeated(GetWorld(), MonsterDefinition, LastDamageKillerController.Get());
	   ASCombatEvents::ReportEnemyKilled(LastDamageKillerController.Get());
    }
    OnMonsterDied.Broadcast();
#if !UE_BUILD_SHIPPING
    const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
    if (GameMode && GameMode->IsActiveBoss(this))
    {
       UE_LOG(LogTemp, Log, TEXT("[BossDebug][Death] Boss=%s Health=%.2f Max=%.2f KillerController=%s DeadTag=%d"),
          *GetName(), OwnedHealthAttributeSet->GetHealth(), OwnedHealthAttributeSet->GetMaxHealth(),
          *GetNameSafe(LastDamageKillerController.Get()), IsDead());
    }
#endif
    SetHealthBarEnabled(false);
    SetTargetedAttackMaterialTint(false);
    if (!bFinalBossPurgeDeath)
    {
       AwardExperienceToKiller();
       if (UASMonsterDropSubsystem* DropSubsystem = GetWorld()->GetSubsystem<UASMonsterDropSubsystem>())
       {
          DropSubsystem->SpawnDrops(MonsterDefinition ? MonsterDefinition->DropGroup : FDataTableRowHandle(),
             GetActorLocation(), LastDamageKillerController.Get());
       }
    }
   if (!bFinalBossPurgeDeath)
   {
      // 웨이브 처치 집계는 BP 오버라이드와 관계없이 항상 보고한다.
      if (AASGameMode* KillGameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
      {
         KillGameMode->OnEnemiesKilled(1, LastDamageKillerController.Get(), bCountsTowardNightWave);
      }
      // 보스 처치 등 추가 보고 (BP에서 오버라이드 가능)
      ReportDeathToGameMode();
   }

    FGameplayTagContainer AttackAbilityTags;
    AttackAbilityTags.AddTag(ASGameplayTags::Ability_Monster_Attack);
    OwnedAbilitySystemComponent->CancelAbilities(&AttackAbilityTags, nullptr, nullptr);

    StopMovementAndAI();
    SetCanBeDamaged(false);
    SetActorEnableCollision(false);
    TInlineComponentArray<UPrimitiveComponent*> PrimitiveComponents(this);
    for (UPrimitiveComponent* PrimitiveComponent : PrimitiveComponents)
    {
       if (PrimitiveComponent)
       {
          PrimitiveComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
          PrimitiveComponent->SetGenerateOverlapEvents(false);
          PrimitiveComponent->SetCanEverAffectNavigation(false);
       }
    }

    const float DespawnDelay = MonsterDefinition ? MonsterDefinition->DeathDespawnDelay : 1.5f;
    if (DespawnDelay <= 0.0f)
    {
       Destroy();
    }
    else
    {
       SetLifeSpan(DespawnDelay);
    }
}

void AASMonsterCharacter::BeginFinalBossPurge(const float Delay)
{
    if (!HasAuthority() || IsDead() || !OwnedHealthAttributeSet || OwnedHealthAttributeSet->GetHealth() <= 0.0f
       || bFinalBossPurgeDeath || !GetWorld())
    {
       return;
    }

    bFinalBossPurgeDeath = true;
    StopMovementAndAI();
    FGameplayTagContainer AttackAbilityTags;
    AttackAbilityTags.AddTag(ASGameplayTags::Ability_Monster_Attack);
    OwnedAbilitySystemComponent->CancelAbilities(&AttackAbilityTags, nullptr, nullptr);

    const float SafeDelay = FMath::IsFinite(Delay) ? FMath::Max(0.0f, Delay) : 0.0f;
    if (SafeDelay <= 0.0f)
    {
       OwnedAbilitySystemComponent->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 0.0f);
       return;
    }
    GetWorldTimerManager().SetTimer(FinalBossPurgeTimerHandle, FTimerDelegate::CreateWeakLambda(this, [this]()
    {
       if (HasAuthority() && !IsDead() && OwnedHealthAttributeSet && OwnedHealthAttributeSet->GetHealth() > 0.0f)
       {
          OwnedAbilitySystemComponent->SetNumericAttributeBase(UASHealthAttributeSet::GetHealthAttribute(), 0.0f);
       }
    }), SafeDelay, false);
}

void AASMonsterCharacter::StopMovementAndAI()
{
    const bool bDisableDeadSpiderTicks = HasAuthority() && IsDead() && IsEliteSpider();
    if (AASMonsterAIController* AIController = Cast<AASMonsterAIController>(GetController()))
    {
       AIController->StopAI(TEXT("Dead"));
       if (bDisableDeadSpiderTicks)
       {
          if (UStateTreeAIComponent* StateTree = AIController->GetStateTreeAIComponent())
          {
             StateTree->SetComponentTickEnabled(false);
          }
          AIController->SetActorTickEnabled(false);
       }
    }

    UCharacterMovementComponent* MovementComponent = GetCharacterMovement();
    MovementComponent->StopMovementImmediately();
    MovementComponent->SetAvoidanceEnabled(false);
    MovementComponent->DisableMovement();
    if (bDisableDeadSpiderTicks)
    {
       MovementComponent->SetComponentTickEnabled(false);
    }
}

void AASMonsterCharacter::ReportDeathToGameMode_Implementation()
{
    if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
    {
       if (GameMode->IsActiveBoss(this)) GameMode->OnBossDefeated();
    }
}

void AASMonsterCharacter::ApplyImpactReaction(const FASCombatImpactContext& ImpactContext)
{
   if (!HasAuthority() || IsDead() || !MonsterDefinition)
   {
     return;
   }

   const UASCombatImpactSettings* ImpactSettings = GetDefault<UASCombatImpactSettings>();
   if (!ImpactSettings)
   {
     return;
   }

   const EASResolvedHitReaction Reaction = ImpactSettings->ResolveMonsterReaction(
     ImpactContext.Preset, MonsterDefinition->StaggerResistance);
   if (Reaction == EASResolvedHitReaction::None || Reaction == EASResolvedHitReaction::VisualOnly)
   {
     return;
   }

   const double CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
   if (CurrentTime < AmmoStunEndTimeSeconds
      || (ImpactContext.Preset == EASImpactPreset::Rapid && CurrentTime < NextRapidImpactReactionTime))
   {
     return;
   }

   if (ApplyHitReact(Reaction) && ImpactContext.Preset == EASImpactPreset::Rapid)
   {
     NextRapidImpactReactionTime = CurrentTime + FMath::Max(0.0f, ImpactSettings->RapidReapplyInterval);
   }
}

bool AASMonsterCharacter::TryApplyAmmoStun(const FASCombatImpactContext& ImpactContext)
{
   if (ImpactContext.AmmoControl.Kind != EASAmmoControlKind::Stun || !HasAuthority() || IsDead()
      || !MonsterDefinition || MonsterDefinition->StaggerResistance != EASStaggerResistance::Normal || !GetWorld())
   {
      return false;
   }

   const auto* ImpactSettings = GetDefault<UASCombatImpactSettings>();
   const double Now = GetWorld()->GetTimeSeconds();
   if (!ImpactSettings || !ImpactContext.AmmoControl.RollStun(Now, NextAmmoStunTimeSeconds))
   {
      return false;
   }

   const EASResolvedHitReaction Reaction = ImpactSettings->ResolveMonsterReaction(
      ImpactContext.Preset, MonsterDefinition->StaggerResistance);
   const float Duration = FMath::Max(ImpactContext.AmmoControl.Duration, ImpactSettings->GetMonsterReactionDuration(Reaction));
   if (!ApplyHitReactForDuration(Duration))
   {
      return false;
   }

   AmmoStunEndTimeSeconds = Now + Duration;
   NextAmmoStunTimeSeconds = AmmoStunEndTimeSeconds + FMath::Max(0.0f, ImpactContext.AmmoControl.StunReapplyCooldown);
   return true;
}

void AASMonsterCharacter::ApplyImpactKnockback(const FASCombatImpactContext& ImpactContext)
{
   if (!HasAuthority() || IsDead() || !MonsterDefinition
      || MonsterDefinition->StaggerResistance != EASStaggerResistance::Normal
      || ImpactContext.KnockbackDistance <= 0.0f)
   {
      return;
   }

   const FVector Direction = ImpactContext.HitDirection.GetSafeNormal2D();
   if (Direction.IsNearlyZero())
   {
      return;
   }

   if (UCharacterMovementComponent* MovementComponent = GetCharacterMovement())
   {
      MovementComponent->StopMovementImmediately();
   }

   // 넉백은 경로를 따르지 않는 이동이다. 내비메시(걸을 수 있는 땅) 밖으로 밀려나면 거기서는 길찾기가 시작되지 않으므로
   // 내비메시가 끝나는 곳에서 멈춘다.
   const FVector Start = GetActorLocation();
   const FVector Destination = UASCharacterMovementComponent::LimitMoveToNavigation(*this, Start,
      Start + Direction * ImpactContext.KnockbackDistance);
   FHitResult BlockingHit;
   SetActorLocation(Destination, true, &BlockingHit, ETeleportType::None);
}

bool AASMonsterCharacter::ApplyHitReact(const EASResolvedHitReaction Reaction)
{
   const UASCombatImpactSettings* ImpactSettings = GetDefault<UASCombatImpactSettings>();
   return ApplyHitReactForDuration(ImpactSettings ? ImpactSettings->GetMonsterReactionDuration(Reaction) : 0.0f);
}

bool AASMonsterCharacter::ApplyHitReactForDuration(const float Duration)
{
   if (!HasAuthority() || IsDead() || !MonsterDefinition || !MonsterDefinition->HitReactEffect)
   {
     return false;
   }

   if (Duration <= 0.0f)
   {
     return false;
   }

   FGameplayEffectContextHandle EffectContext = OwnedAbilitySystemComponent->MakeEffectContext();
   EffectContext.AddSourceObject(this);
   const FGameplayEffectSpecHandle HitReactSpec = OwnedAbilitySystemComponent->MakeOutgoingSpec(
     MonsterDefinition->HitReactEffect, 1.0f, EffectContext);
   if (!HitReactSpec.IsValid())
   {
     return false;
   }
   HitReactSpec.Data->SetDuration(Duration, true);

   OwnedAbilitySystemComponent->ApplyGameplayEffectSpecToSelf(*HitReactSpec.Data.Get());

   FGameplayTagContainer AttackAbilityTags;
   AttackAbilityTags.AddTag(ASGameplayTags::Ability_Monster_Attack);
   OwnedAbilitySystemComponent->CancelAbilities(&AttackAbilityTags, nullptr, nullptr);

   if (AASMonsterAIController* AIController = Cast<AASMonsterAIController>(GetController()))
   {
     AIController->NotifyMonsterHitReact();
   }

   return true;
}

void AASMonsterCharacter::UnbindHealthDelegate()
{
    if (IsValid(OwnedAbilitySystemComponent) && HealthChangedHandle.IsValid())
    {
       OwnedAbilitySystemComponent
          ->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
          .Remove(HealthChangedHandle);
    }

    HealthChangedHandle.Reset();
}

void AASMonsterCharacter::UnbindDamageEffectDelegate()
{
    if (IsValid(OwnedAbilitySystemComponent) && DamageEffectAppliedHandle.IsValid())
    {
       OwnedAbilitySystemComponent->OnGameplayEffectAppliedDelegateToSelf.Remove(DamageEffectAppliedHandle);
    }

    DamageEffectAppliedHandle.Reset();
}

void AASMonsterCharacter::HandleGameplayEffectApplied(UAbilitySystemComponent* TargetAbilitySystemComponent,
    const FGameplayEffectSpec& AppliedEffect, FActiveGameplayEffectHandle ActiveEffectHandle)
{
    if (!HasAuthority())
    {
       return;
    }

    const float DamageMagnitude = AppliedEffect.GetSetByCallerMagnitude(ASGameplayTags::Data_Damage, false, 0.0f);
    if (DamageMagnitude >= 0.0f)
    {
       return;
    }

    const FGameplayEffectContextHandle& EffectContext = AppliedEffect.GetContext();
    AActor* InstigatorActor = EffectContext.GetEffectCauser();
    if (!IsValid(InstigatorActor))
    {
       InstigatorActor = EffectContext.GetOriginalInstigator();
    }
    if (!IsValid(InstigatorActor))
    {
       InstigatorActor = EffectContext.GetInstigator();
    }

    RecordDamageInstigator(InstigatorActor);

    if (IsDead() || bDeathHandlingQueued)
    {
       return;
    }

    NotifyDamagedBy(InstigatorActor);
}

void AASMonsterCharacter::QueueDeathHandling()
{
    if (bDeathHandlingQueued || IsDead() || !GetWorld())
    {
       return;
    }

    bDeathHandlingQueued = true;
    GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
    {
       HandleDeath();
    }));
}

void AASMonsterCharacter::RecordDamageInstigator(AActor* InstigatorActor)
{
    LastDamageKillerController.Reset();

    AController* pController = Cast<AController>(InstigatorActor);
    if (!pController)
    {
       if (const APawn* Pawn = Cast<APawn>(InstigatorActor))
       {
          pController = Pawn->GetController();
       }
       else if (const APawn* OwnerPawn = InstigatorActor ? Cast<APawn>(InstigatorActor->GetOwner()) : nullptr)
       {
          pController = OwnerPawn->GetController();
       }
    }

    if (IsValid(pController) && pController->IsPlayerController())
    {
       LastDamageKillerController = pController;
	   if (HasAuthority() && !IsDead())
	   {
		  const AASGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AASGameMode>() : nullptr;
		  if (GameMode && GameMode->IsActiveBoss(this))
		  {
			 BossDamageContributors.Add(pController);
		  }
	   }
    }
}

void AASMonsterCharacter::AwardExperienceToKiller() const
{
    const int32 Experience = MonsterDefinition ? MonsterDefinition->ExperienceReward : 0;
    AController* KillerController = LastDamageKillerController.Get();
    if (!HasAuthority() || Experience <= 0)
    {
       return;
    }

    const AASGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AASGameMode>() : nullptr;
    if (GameMode && GameMode->IsActiveBoss(this))
    {
       TArray<TWeakObjectPtr<AController>> Contributors;
       Contributors.Reserve(BossDamageContributors.Num());
       for (const TWeakObjectPtr<AController>& Contributor : BossDamageContributors)
       {
          Contributors.Add(Contributor);
       }
       FASExperienceShare::AwardExperienceToContributors(GetWorld(), Experience, Contributors);
       return;
    }

    FASExperienceShare::AwardExperienceNear(GetWorld(), Experience, GetActorLocation(), KillerController);
}
