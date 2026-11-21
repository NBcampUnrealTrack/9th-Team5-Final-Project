#include "GAS/Characters/Enemies/Abilities/ASBossSpiderChargeAbility.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Components/ActorComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
    FVector GetCharacterGroundLocation(const ACharacter& Character)
    {
        FVector Location = Character.GetActorLocation();
        if (const UCapsuleComponent* Capsule = Character.GetCapsuleComponent())
        {
            Location.Z -= Capsule->GetScaledCapsuleHalfHeight();
        }
        return Location;
    }
}

UASBossSpiderChargeAbility::UASBossSpiderChargeAbility()
{
    bStopMovementWhileCasting = false;
    bUseTargetDistance = false;
    WindupPresentationMontage.StartSection = TEXT("WindupStart");
    ActionPresentationMontage.StartSection = TEXT("Launch");
    RecoveryPresentationMontage.StartSection = TEXT("Recovery");
}

void UASBossSpiderChargeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
    if (!HasSkillAuthority())
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    AActor* Target = ResolveChargeTarget();
    FASBossSpiderChargeConfig ConfigSnapshot;
    if (!IsValid(Monster) || !IsValid(Target) || !IsChargeTargetValid(Target) || !ResolveChargeConfig(ConfigSnapshot))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    ActiveConfig = ConfigSnapshot;
    bHasActiveConfig = true;
    const FASBossSpiderChargeConfig* Config = &ActiveConfig;

    LockedTarget = Target;
    bBlockedByWall = false;
    ChargeStartLocation = Monster->GetActorLocation();
    LockedChargeDirection = (Target->GetActorLocation() - ChargeStartLocation).GetSafeNormal2D();
    if (LockedChargeDirection.IsNearlyZero()
        || !ResolveTravelDistance(*Config, *Monster, *Target)
        || !ApplyInitialBlockerSweep(*Config, *Monster))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }

    bCleanupComplete = false;
    HitTargets.Reset();
    bRecoveryStarted = false;
    NextChargeDustDistance = 0.0f;
    bNextChargeDustRight = false;
    ApplyLockedFacing();
    Monster->GetWorldTimerManager().SetTimer(FacingTimerHandle, this, &UASBossSpiderChargeAbility::ApplyLockedFacing,
        FMath::Max(0.005f, Config->StepInterval), true);

    SpawnChargeIndicator(*Config, *Monster);
    StartWindupPresentation();
    OnChargeWindupStarted();
    if (Config->WindupTime <= 0.0f)
    {
        BeginChargeMovement();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(WindupTimerHandle, this,
        &UASBossSpiderChargeAbility::BeginChargeMovement, Config->WindupTime, false);
}

void UASBossSpiderChargeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const bool bReplicatedEndAbility, const bool bWasCancelled)
{
    CleanupCharge(bWasCancelled);
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASBossSpiderChargeAbility::IsInPatternWindup() const
{
    const ACharacter* Character = GetOwnerCharacter();
    return IsActive() && Character && Character->GetWorldTimerManager().IsTimerActive(WindupTimerHandle);
}

void UASBossSpiderChargeAbility::StartWindupPresentation()
{
    PlayPresentationMontage(WindupPresentationMontage);
}

void UASBossSpiderChargeAbility::StartActionPresentation()
{
    if (!PlayPresentationMontage(ActionPresentationMontage))
    {
        StopPresentationMontage();
    }
}

void UASBossSpiderChargeAbility::StartRecoveryPresentation()
{
    if (!PlayPresentationMontage(RecoveryPresentationMontage))
    {
        StopPresentationMontage();
    }
}

AActor* UASBossSpiderChargeAbility::ResolveChargeTarget() const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
    return Targeting ? Targeting->GetTargetActor() : nullptr;
}

bool UASBossSpiderChargeAbility::IsChargeTargetValid(const AActor* Target) const
{
    return IsValid(Target);
}

bool UASBossSpiderChargeAbility::ResolveChargeConfig(FASBossSpiderChargeConfig& OutConfig) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
    if (!Definition || !Definition->PatternSet)
    {
        return false;
    }

    const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
    if (!CurrentSpec)
    {
        return false;
    }

    for (const FGameplayTag& PatternId : CurrentSpec->DynamicAbilityTags)
    {
        FASMonsterPatternEntry PatternEntry;
        if (Definition->PatternSet->ResolvePatternConfig(PatternId, PatternEntry))
        {
            if (const FASBossSpiderChargeConfig* Config = PatternEntry.RuntimeConfig.GetPtr<FASBossSpiderChargeConfig>())
            {
                OutConfig = *Config;
                return true;
            }
        }
    }

    return false;
}

void UASBossSpiderChargeAbility::BeginChargeMovement()
{
    if (!IsActive())
    {
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const FASBossSpiderChargeConfig* Config = bHasActiveConfig ? &ActiveConfig : nullptr;
    // 타깃별 전제 조건(WebBound 등)은 Ability 활성화 전에만 검사한다.
    // 한번 커밋되어 방향과 이동 거리가 잠긴 돌진은 이후 타깃 상태가 바뀌어도 취소하지 않는다.
    if (!IsValid(Monster) || !Config)
    {
        CancelCharge();
        return;
    }

    StopAIMovement();
    SuspendOverlapGuard(*Config, *Monster);
    if (Config->WallImpactRecoveryTime <= 0.0f)
    {
        DestroyChargeIndicator();
    }
    Monster->ForceNetUpdate();
    StartActionPresentation();

    // 부착형 연속 방출기는 빠른 텔레포트 이동에서 꼬리 먼지처럼 보이고,
    // GPU 첫 프레임/컬링 시점에 따라 시작 구간이 비는 문제가 있었다.
    // Launch 자세가 시작되는 즉시 양쪽 발 위치에 독립적인 1회성 버스트를 만든다.
    EmitChargeFootstepDust(*Config, *Monster, 0.0f, -1.0f);
    EmitChargeFootstepDust(*Config, *Monster, 0.0f, 1.0f);
    NextChargeDustDistance = FMath::Max(25.0f, ChargeDustStepSpacing);

    if (Config->MovementStartDelay <= 0.0f)
    {
        StartChargeMovement();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(MovementStartDelayTimerHandle, this,
        &UASBossSpiderChargeAbility::StartChargeMovement, Config->MovementStartDelay, false);
}

void UASBossSpiderChargeAbility::StartChargeMovement()
{
    if (!IsActive())
    {
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const FASBossSpiderChargeConfig* Config = bHasActiveConfig ? &ActiveConfig : nullptr;
    if (!IsValid(Monster) || !Config)
    {
        CancelCharge();
        return;
    }

    DestroyChargeIndicator();
    OnChargeMovementStarted();
    Monster->GetWorldTimerManager().SetTimer(MovementTimerHandle, this,
        &UASBossSpiderChargeAbility::TickChargeMovement, FMath::Max(0.005f, Config->StepInterval), true);
    const float SafeMoveSpeed = FMath::Max(1.0f, Config->MoveSpeed);
    const float MovementTimeout = (ResolvedTravelDistance / SafeMoveSpeed)
        + FMath::Max(Config->MovementTimeoutGrace, Config->StepInterval * 2.0f);
    Monster->GetWorldTimerManager().SetTimer(MovementTimeoutTimerHandle, this,
        &UASBossSpiderChargeAbility::CancelCharge, MovementTimeout, false);
}

void UASBossSpiderChargeAbility::TickChargeMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const FASBossSpiderChargeConfig* Config = bHasActiveConfig ? &ActiveConfig : nullptr;
    if (!IsActive() || !IsValid(Monster) || !Config)
    {
        CancelCharge();
        return;
    }

    const FVector CurrentLocation = Monster->GetActorLocation();
    const float TravelledDistance = FVector::DotProduct(CurrentLocation - ChargeStartLocation, LockedChargeDirection);
    const float RemainingDistance = ResolvedTravelDistance - TravelledDistance;
    if (RemainingDistance <= FMath::Max(0.0f, Config->CompletionTolerance))
    {
        BeginRecovery();
        return;
    }

    const float StepDistance = FMath::Min(Config->MoveSpeed * Config->StepInterval, RemainingDistance);
    FVector NextLocation = CurrentLocation + LockedChargeDirection * StepDistance;

    // 일반 충돌 Sweep은 사용하지 않는다. 플레이어, 알, 몬스터, 트랩을 통과해야 한다.
    NextLocation = ProjectChargeLocationToGround(NextLocation, *Config, *Monster);
    if (!MoveChargeStep(*Monster, CurrentLocation, NextLocation)) return;

    const float UpdatedTravelledDistance = FVector::DotProduct(
        NextLocation - ChargeStartLocation, LockedChargeDirection);
    const float SafeDustSpacing = FMath::Max(25.0f, ChargeDustStepSpacing);
    while (NextChargeDustDistance <= ResolvedTravelDistance
        && UpdatedTravelledDistance >= NextChargeDustDistance)
    {
        EmitChargeFootstepDust(*Config, *Monster, NextChargeDustDistance,
            bNextChargeDustRight ? 1.0f : -1.0f);
        bNextChargeDustRight = !bNextChargeDustRight;
        NextChargeDustDistance += SafeDustSpacing;
    }

    ApplyLockedFacing();
    ApplyChargeDamage(*Config, *Monster);
}

bool UASBossSpiderChargeAbility::MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& End)
{
    FHitResult WallHit;
    if (ActiveConfig.WallImpactRecoveryTime > 0.0f && FindWorldWall(Monster, Start, End, WallHit))
    {
        const float StepDistance = FVector::Dist(Start, End);
        const float SafeFraction = FMath::Max(0.0f, WallHit.Time - 1.0f / FMath::Max(1.0f, StepDistance));
        Monster.SetActorLocation(FMath::Lerp(Start, End, SafeFraction), false, nullptr, ETeleportType::TeleportPhysics);
        bBlockedByWall = true;
        BeginRecovery();
        return false;
    }
    Monster.SetActorLocation(End, false, nullptr, ETeleportType::TeleportPhysics);
    return true;
}

void UASBossSpiderChargeAbility::BeginRecovery()
{
    if (bRecoveryStarted)
    {
        return;
    }

    bRecoveryStarted = true;
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const FASBossSpiderChargeConfig* Config = bHasActiveConfig ? &ActiveConfig : nullptr;
    if (!IsValid(Monster) || !Config)
    {
        CancelCharge();
        return;
    }

    Monster->GetWorldTimerManager().ClearTimer(MovementTimerHandle);
    Monster->GetWorldTimerManager().ClearTimer(MovementTimeoutTimerHandle);
    FGameplayCueParameters StopCueParameters;
    StopCueParameters.Location = GetCharacterGroundLocation(*Monster);
    StopCueParameters.Normal = FVector::UpVector;
    StopCueParameters.RawMagnitude = 220.0f;
    ExecutePresentationCue(GetChargeStopCueTag(), StopCueParameters);

    ResolveEndOverlap(*Config, *Monster);
    Monster->ForceNetUpdate();
    StartRecoveryPresentation();
    OnChargeRecoveryStarted();
    const float RecoveryDuration = GetChargeRecoveryDuration();
    if (RecoveryDuration <= 0.0f)
    {
        FinishCharge();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this,
        &UASBossSpiderChargeAbility::FinishCharge, RecoveryDuration, false);
}

float UASBossSpiderChargeAbility::GetChargeRecoveryDuration() const
{
    return bBlockedByWall ? FMath::Max(ActiveConfig.RecoveryTime, ActiveConfig.WallImpactRecoveryTime) : ActiveConfig.RecoveryTime;
}

void UASBossSpiderChargeAbility::FinishCharge()
{
    if (IsActive())
    {
        FinishComboStep(false);
    }
}

void UASBossSpiderChargeAbility::CancelCharge()
{
    if (IsActive())
    {
        FinishComboStep(true);
    }
}

void UASBossSpiderChargeAbility::CleanupCharge(const bool bWasCancelled)
{
    if (bCleanupComplete)
    {
        return;
    }
    bCleanupComplete = true;

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (IsValid(Monster))
    {
        UWorld* World = Monster->GetWorld();
        if (World)
        {
            World->GetTimerManager().ClearTimer(WindupTimerHandle);
            World->GetTimerManager().ClearTimer(MovementStartDelayTimerHandle);
            World->GetTimerManager().ClearTimer(MovementTimerHandle);
            World->GetTimerManager().ClearTimer(MovementTimeoutTimerHandle);
            World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
            World->GetTimerManager().ClearTimer(FacingTimerHandle);
        }
    }

    DestroyChargeIndicator();
    RestoreOverlapGuard();
    RestoreCharacterMovement();
    RestoreAIFacing();
    LockedTarget.Reset();
    HitTargets.Reset();
    ResolvedTravelDistance = 0.0f;
    NextChargeDustDistance = 0.0f;
    bNextChargeDustRight = false;
    bHasActiveConfig = false;
    bRecoveryStarted = false;
    bBlockedByWall = false;
    OnChargeFinished(bWasCancelled);
}

void UASBossSpiderChargeAbility::ApplyLockedFacing()
{
    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        Monster->RotateTowardFacing(LockedChargeDirection);
    }
}

void UASBossSpiderChargeAbility::RestoreAIFacing()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    AAIController* Controller = Monster ? Cast<AAIController>(Monster->GetController()) : nullptr;
    if (!Controller)
    {
        return;
    }

    UASMonsterTargetingComponent* Targeting = Monster->GetTargetingComponent();
    if (AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr)
    {
        Controller->SetFocus(Target);
    }
    else
    {
        Controller->ClearFocus(EAIFocusPriority::Gameplay);
    }
}

void UASBossSpiderChargeAbility::StopAIMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!Monster || bMovementModeChanged)
    {
        return;
    }

    if (AAIController* Controller = Cast<AAIController>(Monster->GetController()))
    {
        Controller->StopMovement();
    }

    if (UCharacterMovementComponent* Movement = Monster->GetCharacterMovement())
    {
        PreviousMovementMode = Movement->MovementMode;
        PreviousCustomMovementMode = Movement->CustomMovementMode;
        Movement->StopMovementImmediately();
        Movement->DisableMovement();
        bMovementModeChanged = true;
    }
}

void UASBossSpiderChargeAbility::RestoreCharacterMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
    if (!Movement || !bMovementModeChanged)
    {
        return;
    }

    Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
    bMovementModeChanged = false;
}

void UASBossSpiderChargeAbility::SuspendOverlapGuard(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster)
{
    if (Config.OverlapGuardComponentName.IsNone() || SuspendedOverlapGuard.IsValid())
    {
        return;
    }

    TInlineComponentArray<UActorComponent*> Components(&Monster);
    for (UActorComponent* Component : Components)
    {
        if (Component && Component->GetFName() == Config.OverlapGuardComponentName)
        {
            bOverlapGuardTickWasEnabled = Component->IsComponentTickEnabled();
            Component->SetComponentTickEnabled(false);
            SuspendedOverlapGuard = Component;
            return;
        }
    }
}

void UASBossSpiderChargeAbility::RestoreOverlapGuard()
{
    if (UActorComponent* Guard = SuspendedOverlapGuard.Get())
    {
        Guard->SetComponentTickEnabled(bOverlapGuardTickWasEnabled);
    }

    SuspendedOverlapGuard.Reset();
    bOverlapGuardTickWasEnabled = false;
}

bool UASBossSpiderChargeAbility::ResolveTravelDistance(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster, AActor& Target)
{
    const float CenterDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation());
    const float MinimumDistance = FMath::Max(0.0f, Config.MinTravelDistance);
    const float MaximumDistance = FMath::Max(MinimumDistance, Config.MaxTravelDistance);
    ResolvedTravelDistance = FMath::Clamp(CenterDistance + FMath::Max(0.0f, Config.TargetOvershootDistance),
        MinimumDistance, MaximumDistance);
    return ResolvedTravelDistance > 0.0f;
}

bool UASBossSpiderChargeAbility::ApplyInitialBlockerSweep(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster)
{
    UWorld* World = Monster.GetWorld();
    UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
    if (!World || !Capsule)
    {
        return false;
    }

    FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(BossSpiderChargeBlocker), false, &Monster);
    QueryParams.AddIgnoredActor(&Monster);

    FHitResult Hit;
    const FVector EndLocation = ChargeStartLocation + LockedChargeDirection * ResolvedTravelDistance;
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(),
        Capsule->GetScaledCapsuleHalfHeight());
    if (World->SweepSingleByChannel(Hit, ChargeStartLocation, EndLocation, FQuat::Identity,
        Config.BlockerTraceChannel, Shape, QueryParams))
    {
        ResolvedTravelDistance *= FMath::Clamp(Hit.Time, 0.0f, 1.0f);
        bBlockedByWall = Config.WallImpactRecoveryTime > 0.0f;
    }

    const FVector ClippedEnd = ChargeStartLocation + LockedChargeDirection * ResolvedTravelDistance;
    if (Config.WallImpactRecoveryTime > 0.0f && FindWorldWall(Monster, ChargeStartLocation, ClippedEnd, Hit))
    {
        ResolvedTravelDistance = FMath::Max(0.0f, ResolvedTravelDistance * Hit.Time - 1.0f);
        bBlockedByWall = true;
    }
    return ResolvedTravelDistance > FMath::Max(0.0f, Config.CompletionTolerance);
}

bool UASBossSpiderChargeAbility::FindWorldWall(const AASMonsterCharacter& Monster, const FVector& Start,
    const FVector& End, FHitResult& OutHit) const
{
    const UWorld* World = Monster.GetWorld();
    const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
    const UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
    if (!World || !Capsule || !Movement || Start.Equals(End))
    {
        return false;
    }

    const float Radius = Capsule->GetScaledCapsuleRadius();
    const float HalfHeight = FMath::Max(Radius, Capsule->GetScaledCapsuleHalfHeight() - 5.0f);
    const FVector Lift(0.0f, 0.0f, 6.0f);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(ArmoredSpiderChargeWall), false, &Monster);
    const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
    return World->SweepSingleByObjectType(OutHit, Start + Lift, End + Lift, FQuat::Identity, Objects,
        FCollisionShape::MakeCapsule(Radius, HalfHeight), Query)
        && !Movement->IsWalkable(OutHit);
}

void UASBossSpiderChargeAbility::ResolveEndOverlap(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster)
{
    AActor* Target = LockedTarget.Get();
    UCapsuleComponent* MonsterCapsule = Monster.GetCapsuleComponent();
    const ACharacter* TargetCharacter = Cast<ACharacter>(Target);
    UCapsuleComponent* TargetCapsule = TargetCharacter ? TargetCharacter->GetCapsuleComponent() : nullptr;
    if (!IsValid(Target) || !MonsterCapsule || !TargetCapsule)
    {
        return;
    }

    const FVector MonsterLocation = Monster.GetActorLocation();
    const FVector TargetLocation = Target->GetActorLocation();
    FVector SeparationDirection = (MonsterLocation - TargetLocation).GetSafeNormal2D();
    if (SeparationDirection.IsNearlyZero())
    {
        SeparationDirection = -LockedChargeDirection;
    }

    const float RequiredDistance = MonsterCapsule->GetScaledCapsuleRadius()
        + TargetCapsule->GetScaledCapsuleRadius() + FMath::Max(0.0f, Config.EndOverlapSafetyPadding);
    const float CurrentDistance = FVector::Dist2D(MonsterLocation, TargetLocation);
    if (CurrentDistance >= RequiredDistance)
    {
        return;
    }

    const FVector CandidateLocation = MonsterLocation + SeparationDirection * (RequiredDistance - CurrentDistance);
    const FVector GroundedLocation = ProjectChargeLocationToGround(CandidateLocation, Config, Monster);
    FHitResult WallHit;
    if (Config.WallImpactRecoveryTime > 0.0f && FindWorldWall(Monster, MonsterLocation, GroundedLocation, WallHit))
    {
        return;
    }
    Monster.SetActorLocation(GroundedLocation, false, nullptr, ETeleportType::TeleportPhysics);
    Monster.ForceNetUpdate();
}

FVector UASBossSpiderChargeAbility::ProjectChargeLocationToGround(const FVector& CandidateLocation,
    const FASBossSpiderChargeConfig& Config, const AASMonsterCharacter& Monster) const
{
    UWorld* World = Monster.GetWorld();
    if (!World)
    {
        return CandidateLocation;
    }

    FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(BossSpiderChargeGround), false, &Monster);
    QueryParams.AddIgnoredActor(&Monster);
    FHitResult GroundHit;
    const bool bUseWorldCollision = Config.WallImpactRecoveryTime > 0.0f;
    const float StartHeight = bUseWorldCollision ? 25.0f : FMath::Max(0.0f, Config.GroundTraceStartHeight);
    const float TraceDepth = bUseWorldCollision ? 180.0f : FMath::Max(1.0f, Config.GroundTraceDepth);
    const FVector TraceStart = CandidateLocation + FVector::UpVector * StartHeight;
    const FVector TraceEnd = CandidateLocation - FVector::UpVector * TraceDepth;
    const bool bFoundGround = bUseWorldCollision
        ? World->LineTraceSingleByObjectType(GroundHit, TraceStart, TraceEnd,
            FCollisionObjectQueryParams(ECC_WorldStatic), QueryParams)
        : World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, Config.GroundTraceChannel, QueryParams);
    if (!bFoundGround)
    {
        return CandidateLocation;
    }

    const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
    const float CapsuleHalfHeight = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.0f;
    return FVector(CandidateLocation.X, CandidateLocation.Y,
        GroundHit.ImpactPoint.Z + CapsuleHalfHeight + FMath::Max(0.0f, Config.GroundClearance));
}

void UASBossSpiderChargeAbility::EmitChargeFootstepDust(const FASBossSpiderChargeConfig& Config,
    const AASMonsterCharacter& Monster, const float DistanceAlongPath, const float LateralSign)
{
    const FVector RightDirection = FVector::CrossProduct(FVector::UpVector, LockedChargeDirection).GetSafeNormal();
    FVector CandidateLocation = ChargeStartLocation
        + LockedChargeDirection * (DistanceAlongPath - FMath::Max(0.0f, ChargeDustRearOffset))
        + RightDirection * (FMath::Sign(LateralSign) * FMath::Max(0.0f, ChargeDustLateralOffset));

    CandidateLocation = ProjectChargeLocationToGround(CandidateLocation, Config, Monster);
    if (const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent())
    {
        CandidateLocation.Z -= Capsule->GetScaledCapsuleHalfHeight();
    }
    CandidateLocation.Z += 3.0f;

    FGameplayCueParameters DustCueParameters;
    DustCueParameters.Location = CandidateLocation;
    DustCueParameters.Normal = FVector::UpVector;
    DustCueParameters.RawMagnitude = 1.0f;
    ExecutePresentationCue(GetChargeMoveCueTag(), DustCueParameters);
}

void UASBossSpiderChargeAbility::SpawnChargeIndicator(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster)
{
    UWorld* World = Monster.GetWorld();
    if (!World || !Config.IndicatorClass)
    {
        return;
    }

    const float CapsuleRadius = Monster.GetCapsuleComponent()
        ? Monster.GetCapsuleComponent()->GetScaledCapsuleRadius()
        : 0.0f;
    const float LaneWidth = Config.IndicatorWidth > 0.0f
        ? Config.IndicatorWidth
        : (CapsuleRadius + FMath::Max(0.0f, Config.HitPadding)) * 2.0f;
    const FVector IndicatorLocation = ChargeStartLocation + LockedChargeDirection * (ResolvedTravelDistance * 0.5f);
    const FTransform SpawnTransform(LockedChargeDirection.Rotation(), IndicatorLocation);
    AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
        Config.IndicatorClass, SpawnTransform, &Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Indicator)
    {
        return;
    }

    const float TelegraphDuration = Config.WindupTime
        + (Config.WallImpactRecoveryTime > 0.0f ? Config.MovementStartDelay : 0.0f);
    Indicator->InitializeRectangleIndicator(ResolvedTravelDistance, LaneWidth, TelegraphDuration);
    Indicator->FinishSpawning(SpawnTransform);
    ActiveIndicator = Indicator;
}

void UASBossSpiderChargeAbility::DestroyChargeIndicator()
{
    if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
    {
        Indicator->Destroy();
    }

    ActiveIndicator.Reset();
}

void UASBossSpiderChargeAbility::ApplyChargeDamage(const FASBossSpiderChargeConfig& Config,
    AASMonsterCharacter& Monster)
{
    UWorld* World = Monster.GetWorld();
    UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
    UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
    if (!CombatTargets || !Capsule)
    {
        return;
    }

    FASCombatTargetQuery Query;
    Query.SearchOrigin = Monster.GetActorLocation();
    Query.SearchRadius = Capsule->GetScaledCapsuleRadius() + FMath::Max(0.0f, Config.HitPadding);
    Query.Instigator = &Monster;
    Query.bCanHitPlayers = true;

    TArray<FGameplayEffectSpecHandle> EffectSpecs;
    if (FGameplayEffectSpecHandle DamageSpec = MakeConfiguredDamageSpec(Config); DamageSpec.IsValid())
    {
        EffectSpecs.Add(MoveTemp(DamageSpec));
    }
    if (FGameplayEffectSpecHandle StatusSpec = MakeConfiguredStatusSpec(Config); StatusSpec.IsValid())
    {
        EffectSpecs.Add(MoveTemp(StatusSpec));
    }
    if (EffectSpecs.IsEmpty())
    {
        return;
    }

    FASCombatImpactContext ImpactContext;
    ImpactContext.Preset = Config.ImpactPreset;
    ImpactContext.HitLocation = Monster.GetActorLocation();
    ImpactContext.HitDirection = LockedChargeDirection;
    FASCombatApplyResult Result;
    if (Config.WallImpactRecoveryTime > 0.0f)
    {
        Query.Domain = EASCombatTargetDomain::ActorOnly;
        const FCollisionObjectQueryParams Walls(ECC_WorldStatic);
        const FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(ArmoredSpiderChargeHit), false, &Monster);
        for (AActor* Target : CombatTargets->FindActorTargets(Query))
        {
            FHitResult Obstruction;
            if (!IsValid(Target) || HitTargets.ContainsActor(Target)
                || World->LineTraceSingleByObjectType(Obstruction, Query.SearchOrigin,
                    Target->GetActorLocation(), Walls, TraceParams))
            {
                continue;
            }
            if (UASCombatTargetSubsystem::ApplyEffectSpecsToActor(MakeArrayView(EffectSpecs), Target, ImpactContext) > 0)
            {
                HitTargets.AddActor(Target);
                Result.ActorTargets.Add(Target);
            }
        }
    }
    else
    {
        Result = CombatTargets->ResolveAndApply(Query, MakeArrayView(EffectSpecs), ImpactContext, &HitTargets);
    }

    for (AActor* HitActor : Result.ActorTargets)
    {
        if (IsValid(HitActor))
        {
            FGameplayCueParameters ImpactCueParameters;
            if (const ACharacter* HitCharacter = Cast<ACharacter>(HitActor))
            {
                ImpactCueParameters.Location = GetCharacterGroundLocation(*HitCharacter);
            }
            else
            {
                ImpactCueParameters.Location = HitActor->GetActorLocation();
            }
            ImpactCueParameters.Normal = FVector::UpVector;
            ImpactCueParameters.RawMagnitude = 350.0f;
            ExecuteChargeImpactPresentation(ImpactCueParameters);

            ApplyPlayerKnockback(*HitActor, Config);
            OnChargeContact(HitActor);
        }
    }
}

void UASBossSpiderChargeAbility::ExecuteChargeImpactPresentation(
    const FGameplayCueParameters& CueParameters)
{
    ExecutePresentationCue(ASBossSpiderPresentationTags::Charge_Impact, CueParameters);
}

FGameplayTag UASBossSpiderChargeAbility::GetChargeMoveCueTag() const
{
    return ASBossSpiderPresentationTags::Charge_Move;
}

FGameplayTag UASBossSpiderChargeAbility::GetChargeStopCueTag() const
{
    return ASBossSpiderPresentationTags::Charge_Stop;
}

void UASBossSpiderChargeAbility::ApplyPlayerKnockback(AActor& Target,
    const FASBossSpiderChargeConfig& Config) const
{
    ACharacter* TargetCharacter = Cast<ACharacter>(&Target);
    UCharacterMovementComponent* Movement = TargetCharacter ? TargetCharacter->GetCharacterMovement() : nullptr;
    if (!Movement || Config.PlayerKnockbackDistance <= 0.0f)
    {
        return;
    }

    FVector Direction = LockedChargeDirection.GetSafeNormal2D();
    if (Direction.IsNearlyZero())
    {
        const ACharacter* Monster = GetOwnerCharacter();
        Direction = Monster
            ? (TargetCharacter->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D()
            : FVector::ForwardVector;
    }

    TSharedPtr<FRootMotionSource_JumpForce> Knockback = MakeShared<FRootMotionSource_JumpForce>();
    Knockback->InstanceName = TEXT("BossSpiderChargeKnockback");
    Knockback->AccumulateMode = ERootMotionAccumulateMode::Override;
    Knockback->Priority = 500;
    Knockback->Duration = FMath::Max(0.05f, Config.PlayerKnockbackDuration);
    Knockback->Rotation = Direction.Rotation();
    Knockback->Distance = Config.PlayerKnockbackDistance;
    Knockback->Height = FMath::Max(0.0f, Config.PlayerKnockbackHeight);
    Knockback->bDisableTimeout = false;
    Knockback->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
    Knockback->FinishVelocityParams.SetVelocity = FVector::ZeroVector;

    if (AController* TargetController = TargetCharacter->GetController())
    {
        TargetController->StopMovement();
    }
    Movement->StopMovementImmediately();

    // Impact reaction의 State.Staggered가 먼저 적용된 뒤에도 넉백이 이동 모드를
    // 명시적으로 소유한다. 지상 여부 조건을 두면 MOVE_None에서 영원히 실패한다.
    Movement->SetMovementMode(Config.PlayerKnockbackHeight > 0.0f ? MOVE_Falling : MOVE_Walking);

    const uint16 RootMotionSourceId = Movement->ApplyRootMotionSource(Knockback);
    if (RootMotionSourceId == static_cast<uint16>(ERootMotionSourceID::Invalid))
    {
        UE_LOG(LogTemp, Error,
            TEXT("[BossSpiderCharge] Failed to apply player knockback Root Motion to %s."),
            *GetNameSafe(TargetCharacter));
        return;
    }

    TargetCharacter->ForceNetUpdate();
}

FGameplayEffectSpecHandle UASBossSpiderChargeAbility::MakeConfiguredDamageSpec(const FASBossSpiderChargeConfig& Config) const
{
    if (!Config.DamageEffectClass)
    {
        return FGameplayEffectSpecHandle();
    }

    FGameplayEffectSpecHandle DamageSpec = MakeOutgoingGameplayEffectSpec(Config.DamageEffectClass, GetAbilityLevel());
    if (!DamageSpec.IsValid())
    {
        return DamageSpec;
    }

    float AttackPower = 0.0f;
    if (const IAbilitySystemInterface* AbilitySystemOwner = Cast<IAbilitySystemInterface>(GetAvatarActorFromActorInfo()))
    {
        if (const UAbilitySystemComponent* AbilitySystemComponent = AbilitySystemOwner->GetAbilitySystemComponent())
        {
            AttackPower = AbilitySystemComponent->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
        }
    }

    const float Damage = FMath::Max(0.0f, Config.BaseDamage + AttackPower * Config.AttackPowerScale);
    DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
    return DamageSpec;
}

FGameplayEffectSpecHandle UASBossSpiderChargeAbility::MakeConfiguredStatusSpec(const FASBossSpiderChargeConfig& Config) const
{
    return Config.OnHitStatusEffectClass
        ? MakeOutgoingGameplayEffectSpec(Config.OnHitStatusEffectClass, GetAbilityLevel())
        : FGameplayEffectSpecHandle();
}
