#include "GAS/Characters/Enemies/Abilities/ASBossSpiderCeilingSlamAbility.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTargetTypes.h"
#include "AbilitySystemInterface.h"
#include "Characters/ASCharacterMovementComponent.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderCeilingWebTether.h"
#include "Characters/Enemy/BossSpider/ASBossSpiderStoneRupture.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Mass/Monster/Targeting/ASMonsterTargetable.h"
#include "TimerManager.h"
#include "Skills/ASSkillTags.h"

namespace
{
    FVector GetCeilingSlamGroundSample(const AActor& Target)
    {
        const APawn* Pawn = Cast<APawn>(&Target);
        return Pawn ? Pawn->GetNavAgentLocation() : Target.GetActorLocation();
    }

    FVector GetCeilingSlamLandingCapsuleOffset(const UCapsuleComponent& Capsule)
    {
        return FVector::UpVector * (Capsule.GetScaledCapsuleHalfHeight() + UCharacterMovementComponent::MIN_FLOOR_DIST);
    }

    bool FindCeilingSlamFloor(const AASMonsterCharacter& Monster, const FVector& GroundSample,
        const float TraceDepth, FHitResult& FloorHit)
    {
        const UWorld* World = Monster.GetWorld();
        const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
        const UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
        if (!World || !Capsule || !Movement)
        {
            return false;
        }

        FCollisionQueryParams Query(SCENE_QUERY_STAT(BossSpiderCeilingLanding), false, &Monster);
        FCollisionResponseParams Responses;
        Capsule->InitSweepCollisionParams(Query, Responses);
        Responses.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
        const float ProbeHeight = Movement->MaxStepHeight + UCharacterMovementComponent::MAX_FLOOR_DIST;
        return World->LineTraceSingleByChannel(FloorHit, GroundSample + FVector::UpVector * ProbeHeight,
            GroundSample - FVector::UpVector * FMath::Max(ProbeHeight, TraceDepth),
            Capsule->GetCollisionObjectType(), Query, Responses)
            && Movement->IsWalkable(FloorHit);
    }

    float GetCeilingSlamActorCapsuleRadius(const AActor& Actor)
    {
        const ACharacter* Character = Cast<ACharacter>(&Actor);
        const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
        return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
    }

    bool CanOverlapCeilingSlamLanding(const AASPlayerCharacter& Player, const UCapsuleComponent* PlayerCapsule,
        const UCapsuleComponent& MonsterCapsule, const double GroundZ)
    {
        if (!Player.GetActorEnableCollision() || !PlayerCapsule || !PlayerCapsule->IsQueryCollisionEnabled())
        {
            return false;
        }

        const double PlayerCenterZ = PlayerCapsule->GetComponentLocation().Z;
        const double PlayerHalfHeight = PlayerCapsule->GetScaledCapsuleHalfHeight();
        const double MonsterTopZ = GroundZ + 2.0 * MonsterCapsule.GetScaledCapsuleHalfHeight();
        return PlayerCenterZ + PlayerHalfHeight > GroundZ && PlayerCenterZ - PlayerHalfHeight < MonsterTopZ;
    }
}

UASBossSpiderCeilingSlamAbility::UASBossSpiderCeilingSlamAbility()
{
	CompletionEventTag = ASGameplayTags::Event_Monster_ComboStep_SpiderCeilingSlamFinished;
}

void UASBossSpiderCeilingSlamAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
    if (!HasSkillAuthority())
    {
        FinishComboStep(true);
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterTargetingComponent* Targeting = Monster ? Monster->GetTargetingComponent() : nullptr;
    AActor* Target = Targeting ? Targeting->GetTargetActor() : nullptr;
    FASBossSpiderCeilingSlamConfig ConfigSnapshot;
    FASMonsterPatternEntry PatternSnapshot;
    if (!IsValid(Monster) || !IsValid(Target)
        || !ResolveCeilingSlamConfig(ConfigSnapshot, PatternSnapshot)
        || !ConfigSnapshot.IndicatorClass || !ConfigSnapshot.DamageEffectClass || !ConfigSnapshot.CeilingUntargetableEffectClass
        || !IsTargetInActivationRange(*Monster, *Target, PatternSnapshot))
    {
        FinishComboStep(true);
        return;
    }

    const FVector InitialFacing = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
    if (InitialFacing.IsNearlyZero() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        FinishComboStep(true);
        return;
    }

    ActiveConfig = ConfigSnapshot;
    ActivePattern = PatternSnapshot;
    LockedTarget = Target;
    RiseOrigin = Monster->GetActorLocation();
    LockedLandingLocation = ResolveGroundLocation(GetCeilingSlamGroundSample(*Target));
    ActualLandingGroundLocation = FVector::ZeroVector;
    LockedFacing = InitialFacing;
    NextShockwaveIndex = 0;
    bHasActiveConfig = true;
    bCleanupComplete = false;
    bIsElevated = false;
    bHasLanded = false;
    bShockwavesComplete = false;
    bRecoveryComplete = false;
    bMeshShadowStateCaptured = false;
    bPreviousMeshCastShadow = true;
    StopAIMovement();
    ApplyCeilingUntargetableEffect();
    BeginRise();
}

void UASBossSpiderCeilingSlamAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const bool bReplicatedEndAbility, const bool bWasCancelled)
{
    CleanupCeilingSlam(bWasCancelled);
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASBossSpiderCeilingSlamAbility::StartWindupPresentation()
{
    PlayPresentationMontage(RisePresentationMontage);
    PlayPresentationAudio(ASBossSpiderAudioTags::CeilingSlam_WindupVoice);
}

void UASBossSpiderCeilingSlamAbility::StartActionPresentation()
{
    if (!PlayPresentationMontage(LandingPresentationMontage))
    {
        StopPresentationMontage();
    }
}

bool UASBossSpiderCeilingSlamAbility::ResolveCeilingSlamConfig(FASBossSpiderCeilingSlamConfig& OutConfig,
    FASMonsterPatternEntry& OutPattern) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
    const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
    if (!Definition || !Definition->PatternSet || !CurrentSpec)
    {
        return false;
    }

    const auto TryResolvePattern = [&Definition, &OutConfig, &OutPattern](const FGameplayTag& PatternId)
    {
        FASMonsterPatternEntry Pattern;
        if (Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
        {
            if (const FASBossSpiderCeilingSlamConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderCeilingSlamConfig>())
            {
                OutConfig = *Config;
                OutPattern = Pattern;
                return true;
            }
        }
        return false;
    };

    for (const FGameplayTag& PatternId : CurrentSpec->GetDynamicSpecSourceTags())
    {
        if (TryResolvePattern(PatternId))
        {
            return true;
        }
    }

    // A Combo-owned core step is granted through MonsterDefinition, not PatternSet.
    // It therefore has no PatternId DynamicAbilityTag and must resolve the public pattern explicitly.
    const FGameplayTag CeilingSlamPatternId = FGameplayTag::RequestGameplayTag(
        TEXT("Ability.Monster.Attack.Spider.CeilingSlam"), false);
    if (CeilingSlamPatternId.IsValid() && TryResolvePattern(CeilingSlamPatternId))
    {
        return true;
    }

    return false;
}

bool UASBossSpiderCeilingSlamAbility::IsTargetInActivationRange(const AASMonsterCharacter& Monster,
    const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
    const float SurfaceDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
        - GetCeilingSlamActorCapsuleRadius(Monster) - GetCeilingSlamActorCapsuleRadius(Target);
    const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
    float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
    if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
    {
        MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
    }
    return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

void UASBossSpiderCeilingSlamAbility::BeginRise()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    StartWindupPresentation();

    if (ActiveConfig.RiseMovementStartDelay <= 0.0f)
    {
        AttachRiseWeb();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(RiseStartTimerHandle, this, &ThisClass::AttachRiseWeb,
        ActiveConfig.RiseMovementStartDelay, false);
}

void UASBossSpiderCeilingSlamAbility::AttachRiseWeb()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsActive() || !bHasActiveConfig || !IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    SpawnCeilingWebTether();
    PlayPresentationAudio(ASBossSpiderAudioTags::CeilingSlam_WebShot);

    const float LeadTime = FMath::Max(0.0f, ActiveConfig.WebAttachLeadTime);
    if (LeadTime <= 0.0f)
    {
        BeginRiseMovement();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(WebAttachTimerHandle, this, &ThisClass::BeginRiseMovement,
        LeadTime, false);
}

void UASBossSpiderCeilingSlamAbility::BeginRiseMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsActive() || !bHasActiveConfig || !IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    PhaseStartTime = Monster->GetWorld()->GetTimeSeconds();
    DisableElevatedMeshShadow();
    PlayPresentationAudio(ASBossSpiderPresentationTags::CeilingSlam_Rise);
    OnCeilingSlamRiseStarted();

    UpdateRise();
    Monster->GetWorldTimerManager().SetTimer(RiseTimerHandle, this, &ThisClass::UpdateRise, 0.02f, true);
}

void UASBossSpiderCeilingSlamAbility::UpdateRise()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsActive() || !bHasActiveConfig || !IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    const float Alpha = FMath::Clamp(static_cast<float>((Monster->GetWorld()->GetTimeSeconds() - PhaseStartTime)
        / FMath::Max(0.05f, ActiveConfig.RiseDuration)), 0.0f, 1.0f);
    Monster->SetActorLocation(RiseOrigin + FVector::UpVector * ActiveConfig.RiseHeight * Alpha, false, nullptr,
        ETeleportType::TeleportPhysics);
    bIsElevated = true;
    if (Alpha >= 1.0f)
    {
        Monster->GetWorldTimerManager().ClearTimer(RiseTimerHandle);
        BeginTracking();
    }
}

void UASBossSpiderCeilingSlamAbility::BeginTracking()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    PhaseStartTime = Monster->GetWorld()->GetTimeSeconds();
    SpawnIndicator(FMath::Max(0.05f, ActiveConfig.TargetTrackingDuration), false);
    StartPresentationAudioLoop(ASBossSpiderAudioTags::CeilingSlam_Track);
    OnCeilingSlamTrackingStarted();
    UpdateTracking();
    if (ActiveConfig.TargetTrackingDuration > 0.0f)
    {
        Monster->GetWorldTimerManager().SetTimer(TrackingTimerHandle, this, &ThisClass::UpdateTracking, 0.02f, true);
    }
}

void UASBossSpiderCeilingSlamAbility::UpdateTracking()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsActive() || !bHasActiveConfig || !IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    if (const AActor* Target = LockedTarget.Get())
    {
        LockedLandingLocation = ResolveGroundLocation(GetCeilingSlamGroundSample(*Target));
        const FVector UpdatedFacing = (LockedLandingLocation - RiseOrigin).GetSafeNormal2D();
        if (!UpdatedFacing.IsNearlyZero())
        {
            LockedFacing = UpdatedFacing;
        }
    }
    if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
    {
        Indicator->SetActorLocation(LockedLandingLocation, false, nullptr, ETeleportType::TeleportPhysics);
    }

    const float Elapsed = static_cast<float>(Monster->GetWorld()->GetTimeSeconds() - PhaseStartTime);
    if (Elapsed >= ActiveConfig.TargetTrackingDuration)
    {
        Monster->GetWorldTimerManager().ClearTimer(TrackingTimerHandle);
        BeginLandingTelegraph();
    }
}

void UASBossSpiderCeilingSlamAbility::BeginLandingTelegraph()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    DestroyIndicator();
    DestroyCeilingWebTether();
    SpawnIndicator(ActiveConfig.LandingTelegraphDuration, true);
    StopPresentationAudioLoop(ASBossSpiderAudioTags::CeilingSlam_Track);
    OnCeilingSlamLandingTelegraph(LockedLandingLocation);

    FGameplayCueParameters CueParameters;
    CueParameters.Location = LockedLandingLocation;
    CueParameters.Normal = FVector::DownVector;
    CueParameters.RawMagnitude = ActiveConfig.LandingTelegraphDuration;
    ExecutePresentationCue(ASBossSpiderPresentationTags::CeilingSlam_Fall, CueParameters);

    Monster->GetWorldTimerManager().SetTimer(LandingTimerHandle, this, &ThisClass::LandAndApplyImpact,
        ActiveConfig.LandingTelegraphDuration, false);
}

void UASBossSpiderCeilingSlamAbility::LandAndApplyImpact()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsActive() || !bHasActiveConfig || !IsValid(Monster))
    {
        CancelCeilingSlam();
        return;
    }

    DestroyIndicator();
    // 원래 착지점에서 타격을 확정한 뒤 겹친 피격 플레이어를 먼저 이격한다.
    const TArray<AActor*> HitActors = ApplyRadialDamage(LockedLandingLocation, ActiveConfig.LandingRadius, 1.0f, true);
    if (!IsActive() || !IsValid(Monster))
    {
        return;
    }
    ApplyLandingKnockback(*Monster, HitActors);

    const UCapsuleComponent* MonsterCapsule = Monster->GetCapsuleComponent();
    const TOptional<FVector> PhysicalLandingGround = ResolvePhysicalLandingGround(LockedLandingLocation);
    if (!MonsterCapsule || !PhysicalLandingGround.IsSet())
    {
        CancelCeilingSlam();
        return;
    }
    const FVector CapsuleLocation = PhysicalLandingGround.GetValue() + GetCeilingSlamLandingCapsuleOffset(*MonsterCapsule);
    if (!Monster->SetActorLocation(CapsuleLocation, false, nullptr, ETeleportType::TeleportPhysics)
        && !Monster->GetActorLocation().Equals(CapsuleLocation))
    {
        CancelCeilingSlam();
        return;
    }
    ActualLandingGroundLocation = PhysicalLandingGround.GetValue();
    bIsElevated = false;
    bHasLanded = true;
    RestoreElevatedMeshShadow();
    RemoveCeilingUntargetableEffect();
    StartActionPresentation();
    PlayPresentationAudio(ASBossSpiderPresentationTags::CeilingSlam_Land, LockedLandingLocation);
    OnCeilingSlamLanded(LockedLandingLocation);

    AASBossSpiderStoneRupture::Spawn(ActiveConfig.StoneRuptureClass, *Monster, LockedLandingLocation,
        ActiveConfig.LandingRadius * 0.68f, ActiveConfig.LandingRadius * 0.33f, true);

	if (bFinishAfterLanding)
	{
		FinishCeilingSlam();
		return;
	}

    BeginRecovery();
    BeginNextShockwave();
}

void UASBossSpiderCeilingSlamAbility::BeginNextShockwave()
{
    if (!IsActive() || !bHasActiveConfig)
    {
        CancelCeilingSlam();
        return;
    }

    const int32 ShockwaveCount = FMath::Clamp(ActiveConfig.ShockwaveCount, 0, 3);
    if (NextShockwaveIndex >= ShockwaveCount)
    {
        bShockwavesComplete = true;
        TryFinishCeilingSlam();
        return;
    }

    ++NextShockwaveIndex;
    ApplyRadialDamage(ActualLandingGroundLocation, ActiveConfig.ShockwaveRadius, ActiveConfig.ShockwaveDamageMultiplier, false);
    OnCeilingSlamShockwave(NextShockwaveIndex, ActualLandingGroundLocation, ActiveConfig.ShockwaveRadius);

    FGameplayCueParameters CueParameters;
    CueParameters.Location = ActualLandingGroundLocation;
    CueParameters.Normal = FVector::UpVector;
    CueParameters.RawMagnitude = ActiveConfig.ShockwaveRadius;
    CueParameters.GameplayEffectLevel = NextShockwaveIndex;
    ExecutePresentationCue(ASBossSpiderPresentationTags::CeilingSlam_Shockwave, CueParameters);

    if (NextShockwaveIndex >= ShockwaveCount)
    {
        bShockwavesComplete = true;
        TryFinishCeilingSlam();
        return;
    }

    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        Monster->GetWorldTimerManager().SetTimer(ShockwaveTimerHandle, this, &ThisClass::BeginNextShockwave,
            FMath::Max(0.01f, ActiveConfig.ShockwaveInterval), false);
    }
}

void UASBossSpiderCeilingSlamAbility::BeginRecovery()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || !bHasActiveConfig)
    {
        CancelCeilingSlam();
        return;
    }

    if (ActiveConfig.RecoveryTime <= 0.0f)
    {
        CompleteRecovery();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this, &ThisClass::CompleteRecovery,
        ActiveConfig.RecoveryTime, false);
}

void UASBossSpiderCeilingSlamAbility::CompleteRecovery()
{
    if (!IsActive())
    {
        return;
    }

    bRecoveryComplete = true;
    TryFinishCeilingSlam();
}

void UASBossSpiderCeilingSlamAbility::TryFinishCeilingSlam()
{
    if (IsActive() && bShockwavesComplete && bRecoveryComplete)
    {
        FinishCeilingSlam();
    }
}

void UASBossSpiderCeilingSlamAbility::FinishCeilingSlam()
{
    if (IsActive())
    {
        const FGameplayEventData CompletionPayload = MakeLandingCompletionPayload();
        FinishComboStep(false, &CompletionPayload);
    }
}

FGameplayEventData UASBossSpiderCeilingSlamAbility::MakeLandingCompletionPayload() const
{
	FGameplayEventData CompletionPayload;
	FGameplayAbilityTargetData_LocationInfo* LocationData = new FGameplayAbilityTargetData_LocationInfo();
	LocationData->SourceLocation.LocationType = EGameplayAbilityTargetingLocationType::LiteralTransform;
	LocationData->SourceLocation.LiteralTransform = FTransform(RiseOrigin);
	LocationData->TargetLocation.LocationType = EGameplayAbilityTargetingLocationType::LiteralTransform;
	LocationData->TargetLocation.LiteralTransform = FTransform(ActualLandingGroundLocation);
	CompletionPayload.TargetData.Add(LocationData);
	CompletionPayload.Target = LockedTarget.Get();
	return CompletionPayload;
}

void UASBossSpiderCeilingSlamAbility::CancelCeilingSlam()
{
    if (IsActive())
    {
        FinishComboStep(true);
    }
}

void UASBossSpiderCeilingSlamAbility::CleanupCeilingSlam(const bool bWasCancelled)
{
    if (bCleanupComplete)
    {
        return;
    }
    bCleanupComplete = true;

    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        if (UWorld* World = Monster->GetWorld())
        {
            World->GetTimerManager().ClearTimer(RiseStartTimerHandle);
            World->GetTimerManager().ClearTimer(WebAttachTimerHandle);
            World->GetTimerManager().ClearTimer(RiseTimerHandle);
            World->GetTimerManager().ClearTimer(TrackingTimerHandle);
            World->GetTimerManager().ClearTimer(LandingTimerHandle);
            World->GetTimerManager().ClearTimer(ShockwaveTimerHandle);
            World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
        }
        if (bWasCancelled && bIsElevated && !bHasLanded)
        {
            if (UWorld* World = Monster->GetWorld();
                World && !World->EncroachingBlockingGeometry(Monster, RiseOrigin, Monster->GetActorRotation()))
            {
                Monster->SetActorLocation(RiseOrigin, false, nullptr, ETeleportType::TeleportPhysics);
            }
            else
            {
                PreviousMovementMode = MOVE_Falling;
            }
        }
    }

    DestroyIndicator();
    DestroyCeilingWebTether();
    RemoveCeilingUntargetableEffect();
    RestoreElevatedMeshShadow();
    RestoreCharacterMovement();
    RestoreAIFacing();
    LockedTarget.Reset();
    bHasActiveConfig = false;
    bIsElevated = false;
    bShockwavesComplete = false;
    bRecoveryComplete = false;
    OnCeilingSlamFinished(bWasCancelled);
}

void UASBossSpiderCeilingSlamAbility::DisableElevatedMeshShadow()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    USkeletalMeshComponent* MeshComponent = Monster ? Monster->GetMesh() : nullptr;
    if (!Monster || !MeshComponent || bMeshShadowStateCaptured)
    {
        return;
    }

    bPreviousMeshCastShadow = MeshComponent->CastShadow;
    bMeshShadowStateCaptured = true;
    Monster->SetMonsterMeshShadowEnabled(false);
}

void UASBossSpiderCeilingSlamAbility::RestoreElevatedMeshShadow()
{
    if (!bMeshShadowStateCaptured)
    {
        return;
    }

    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        Monster->SetMonsterMeshShadowEnabled(bPreviousMeshCastShadow);
    }
    bMeshShadowStateCaptured = false;
}

void UASBossSpiderCeilingSlamAbility::SpawnCeilingWebTether()
{
    if (ActiveWebTether.IsValid() || !ActiveConfig.CeilingWebTetherClass)
    {
        return;
    }

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    if (!IsValid(Monster) || !World)
    {
        return;
    }

    const FVector CeilingAnchor = RiseOrigin + FVector::UpVector * ActiveConfig.RiseHeight;
    const FTransform SpawnTransform(FRotator::ZeroRotator, RiseOrigin);
    AASBossSpiderCeilingWebTether* Tether = World->SpawnActorDeferred<AASBossSpiderCeilingWebTether>(
        ActiveConfig.CeilingWebTetherClass, SpawnTransform, Monster, Monster,
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Tether)
    {
        return;
    }

    Tether->InitializeTether(Monster, CeilingAnchor);
    Tether->FinishSpawning(SpawnTransform);
    ActiveWebTether = Tether;
}

void UASBossSpiderCeilingSlamAbility::DestroyCeilingWebTether()
{
    if (AASBossSpiderCeilingWebTether* Tether = ActiveWebTether.Get())
    {
        Tether->Destroy();
    }
    ActiveWebTether.Reset();
}

FVector UASBossSpiderCeilingSlamAbility::ResolveGroundLocation(const FVector& CandidateLocation) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!Monster)
    {
        return CandidateLocation;
    }

    // 표적 발 높이부터 바닥을 찾는다. 발보다 훨씬 높은 수평 벽 윗면은 착지점에서 제외한다.
    FHitResult FloorHit;
    if (FindCeilingSlamFloor(*Monster, CandidateLocation, ActiveConfig.RiseHeight, FloorHit))
    {
        return FloorHit.ImpactPoint;
    }
    return CandidateLocation;
}

void UASBossSpiderCeilingSlamAbility::ApplyLandingKnockback(const AASMonsterCharacter& Monster,
    const TConstArrayView<AActor*> HitActors)
{
    const UCapsuleComponent* MonsterCapsule = Monster.GetCapsuleComponent();
    for (AActor* HitActor : HitActors)
    {
        AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(HitActor);
        if (!IsValid(Player))
        {
            continue;
        }

        const FVector FromImpact = Player->GetActorLocation() - LockedLandingLocation;
        const FVector OutwardDirection = FromImpact.GetSafeNormal2D();
        const FVector KnockbackDirection = OutwardDirection.IsNearlyZero() ? LockedFacing : OutwardDirection;
        const double StartDistance = FVector::DotProduct(FromImpact, KnockbackDirection);
        const float HitRadius = IASMonsterTargetable::Execute_GetMonsterTargetRadius(Player);
        const float ExitRadius = FMath::Max(1.0f, ActiveConfig.LandingRadius)
            + FMath::Max(0.0f, HitRadius) + FMath::Max(1.0f, ActiveConfig.LandingKnockbackClearance);

        const UCapsuleComponent* PlayerCapsule = Player->GetCapsuleComponent();
        double SeparationDistance = 0.0;
        if (MonsterCapsule && CanOverlapCeilingSlamLanding(*Player, PlayerCapsule, *MonsterCapsule,
            LockedLandingLocation.Z))
        {
            const double RequiredDistance = MonsterCapsule->GetScaledCapsuleRadius()
                + PlayerCapsule->GetScaledCapsuleRadius() + FMath::Max(0.0f, ActiveConfig.LandingCapsuleClearance);
            SeparationDistance = FMath::Max(0.0, RequiredDistance - StartDistance);
        }

        const float KnockbackDistance = static_cast<float>(ExitRadius - StartDistance);
        Player->ApplyLandingKnockback(KnockbackDirection, KnockbackDistance, ActiveConfig.LandingKnockbackHeight,
            ActiveConfig.LandingKnockbackDuration, static_cast<float>(SeparationDistance));
    }
}

TOptional<FVector> UASBossSpiderCeilingSlamAbility::ResolvePhysicalLandingGround(const FVector& ImpactLocation) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    const UCapsuleComponent* MonsterCapsule = Monster ? Monster->GetCapsuleComponent() : nullptr;
    const UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
    if (!World || !MonsterCapsule || !Movement)
    {
        return {};
    }

    const float MonsterRadius = MonsterCapsule->GetScaledCapsuleRadius();
    FVector ResolvedLocation = ImpactLocation;
    // 두 번 순회하면 2~4인 협동 플레이에서 첫 분리로 다른 Capsule과 겹치는 경우도 해소한다.
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        bool bAdjustedThisPass = false;
        for (TActorIterator<AASPlayerCharacter> It(World); It; ++It)
        {
            const AASPlayerCharacter* Player = *It;
            if (!IsValid(Player))
            {
                continue;
            }

            const UCapsuleComponent* PlayerCapsule = Player->GetCapsuleComponent();
            // 착지 피해로 쓰러진 플레이어도 Capsule 충돌은 유지된다.
            if (!CanOverlapCeilingSlamLanding(*Player, PlayerCapsule, *MonsterCapsule, ImpactLocation.Z))
            {
                continue;
            }

            FVector AwayFromPlayer = ResolvedLocation - Player->GetActorLocation();
            AwayFromPlayer.Z = 0.0f;
            const float CurrentDistance = AwayFromPlayer.Size();
            const float RequiredDistance = MonsterRadius + PlayerCapsule->GetScaledCapsuleRadius()
                + FMath::Max(0.0f, ActiveConfig.LandingCapsuleClearance);
            if (CurrentDistance >= RequiredDistance)
            {
                continue;
            }

            FVector SeparationDirection = CurrentDistance > KINDA_SMALL_NUMBER
                ? AwayFromPlayer / CurrentDistance
                : -LockedFacing.GetSafeNormal2D();
            if (SeparationDirection.IsNearlyZero())
            {
                SeparationDirection = FVector::BackwardVector;
            }
            ResolvedLocation += SeparationDirection * (RequiredDistance - CurrentDistance);
            bAdjustedThisPass = true;
        }
        if (!bAdjustedThisPass)
        {
            break;
        }
    }
    const FVector CapsuleOffset = GetCeilingSlamLandingCapsuleOffset(*MonsterCapsule);
    const FRotator Rotation = Monster->GetActorRotation();
    const float FloorTolerance = Movement->MaxStepHeight + UCharacterMovementComponent::MAX_FLOOR_DIST;
    const auto FindLandingOnGround = [&](const FVector& GroundSample, FVector& OutGroundLocation)
    {
        FHitResult FloorHit;
        if (!FindCeilingSlamFloor(*Monster, GroundSample, FloorTolerance, FloorHit))
        {
            return false;
        }

        const FVector CapsuleLocation = FloorHit.ImpactPoint + CapsuleOffset;
        if (World->EncroachingBlockingGeometry(Monster, CapsuleLocation, Rotation))
        {
            return false;
        }

        // 착지 자리는 이 보스가 걸을 수 있는 땅(내비메시) 위여야 한다. 내비메시 밖에 내려앉으면 길찾기를 시작하지 못해
        // 그 자리에 서 있게 된다. 밖인 후보는 건너뛰고 아래의 둘레 후보와 떠오른 자리에서 다시 찾는다.
        FVector NavigableGround;
        if (!UASCharacterMovementComponent::FindNavigableSpot(*Monster, FloorHit.ImpactPoint, 0.0, NavigableGround))
        {
            return false;
        }

        OutGroundLocation = FloorHit.ImpactPoint;
        return true;
    };

    FVector LandingLocation;
    // 월드 겹침의 수직 보정은 벽 위로 밀어 올릴 수 있다. 같은 층의 수평 위치를 먼저 찾는다.
    for (const FVector& SearchOrigin : {ResolvedLocation, RiseOrigin - CapsuleOffset})
    {
        if (FindLandingOnGround(SearchOrigin, LandingLocation))
        {
            return LandingLocation;
        }

        FVector Adjustment = FVector::ZeroVector;
        World->EncroachingBlockingGeometry(Monster, SearchOrigin + CapsuleOffset, Rotation, &Adjustment);
        Adjustment.Z = 0.0f;
        if (!Adjustment.IsNearlyZero() && FindLandingOnGround(SearchOrigin + Adjustment, LandingLocation))
        {
            return LandingLocation;
        }

        const FVector SearchDirection = Adjustment.IsNearlyZero() ? -LockedFacing : Adjustment.GetSafeNormal2D();
        constexpr int32 DirectionCount = 8;
        for (const float Distance : {MonsterRadius, MonsterRadius * 2.0f})
        {
            for (int32 Index = 0; Index < DirectionCount; ++Index)
            {
                const FVector Direction = SearchDirection.RotateAngleAxis(360.0f * Index / DirectionCount, FVector::UpVector);
                if (FindLandingOnGround(SearchOrigin + Direction * Distance, LandingLocation))
                {
                    return LandingLocation;
                }
            }
        }
    }
    return {};
}

void UASBossSpiderCeilingSlamAbility::SpawnIndicator(const float Duration, const bool bUseVisualProgress)
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    if (!World || !ActiveConfig.IndicatorClass)
    {
        return;
    }

    const FTransform SpawnTransform(FRotator::ZeroRotator, LockedLandingLocation);
    AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
        ActiveConfig.IndicatorClass, SpawnTransform, Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Indicator)
    {
        return;
    }

    // AASMonsterAttackIndicatorActor derives visual Fill from Duration. During target tracking the ring must only
    // move, so retain a near-zero progress until this Ability destroys it at location lock.
    const float IndicatorDuration = bUseVisualProgress ? FMath::Max(0.05f, Duration) : 3600.0f;
    Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, ActiveConfig.LandingRadius, 0.0f, 0.0f,
        IndicatorDuration);
    Indicator->FinishSpawning(SpawnTransform);
    ActiveIndicator = Indicator;
}

void UASBossSpiderCeilingSlamAbility::DestroyIndicator()
{
    if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
    {
        Indicator->Destroy();
    }
    ActiveIndicator.Reset();
}

TArray<AActor*> UASBossSpiderCeilingSlamAbility::ApplyRadialDamage(const FVector& Origin, const float Radius,
    const float DamageMultiplier, const bool bApplyStatus)
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
    if (!CombatTargets || !IsValid(Monster))
    {
        return {};
    }

    TArray<FGameplayEffectSpecHandle> EffectSpecs;
    if (FGameplayEffectSpecHandle DamageSpec = MakeConfiguredDamageSpec(DamageMultiplier); DamageSpec.IsValid())
    {
        EffectSpecs.Add(MoveTemp(DamageSpec));
    }
    if (bApplyStatus)
    {
        if (FGameplayEffectSpecHandle StatusSpec = MakeConfiguredLandingStatusSpec(); StatusSpec.IsValid())
        {
            EffectSpecs.Add(MoveTemp(StatusSpec));
        }
    }
    if (EffectSpecs.IsEmpty())
    {
        return {};
    }

    FASCombatTargetQuery Query;
    Query.Shape = EASCombatTargetShape::Radius;
    Query.SearchOrigin = Origin;
    Query.SearchRadius = FMath::Max(1.0f, Radius);
    Query.Instigator = Monster;
    Query.Domain = EASCombatTargetDomain::ActorOnly;
    Query.bCanHitPlayers = true;

    FASCombatImpactContext ImpactContext;
    ImpactContext.Preset = ActiveConfig.ImpactPreset;
    ImpactContext.HitLocation = Origin;
    ImpactContext.HitDirection = FVector::DownVector;
    return CombatTargets->ResolveAndApply(Query, MakeArrayView(EffectSpecs), ImpactContext).ActorTargets;
}

FGameplayEffectSpecHandle UASBossSpiderCeilingSlamAbility::MakeConfiguredDamageSpec(const float DamageMultiplier) const
{
    if (!ActiveConfig.DamageEffectClass)
    {
        return FGameplayEffectSpecHandle();
    }

    FGameplayEffectSpecHandle DamageSpec = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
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
    const float Damage = FMath::Max(0.0f, (ActiveConfig.LandingBaseDamage
        + AttackPower * ActiveConfig.LandingAttackPowerScale) * FMath::Max(0.0f, DamageMultiplier));
    DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
    return DamageSpec;
}

FGameplayEffectSpecHandle UASBossSpiderCeilingSlamAbility::MakeConfiguredLandingStatusSpec() const
{
    return ActiveConfig.OnLandingStatusEffectClass
        ? MakeOutgoingGameplayEffectSpec(ActiveConfig.OnLandingStatusEffectClass, GetAbilityLevel())
        : FGameplayEffectSpecHandle();
}

void UASBossSpiderCeilingSlamAbility::ApplyCeilingUntargetableEffect()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UAbilitySystemComponent* ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
    if (!ASC || !ActiveConfig.CeilingUntargetableEffectClass)
    {
        return;
    }

    FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
    Context.AddSourceObject(this);
    FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(ActiveConfig.CeilingUntargetableEffectClass, GetAbilityLevel(), Context);
    if (Spec.IsValid())
    {
        CeilingUntargetableEffectHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
    }
}

void UASBossSpiderCeilingSlamAbility::RemoveCeilingUntargetableEffect()
{
    if (!CeilingUntargetableEffectHandle.IsValid())
    {
        return;
    }
    if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
    {
        if (UAbilitySystemComponent* ASC = Monster->GetAbilitySystemComponent())
        {
            ASC->RemoveActiveGameplayEffect(CeilingUntargetableEffectHandle);
        }
    }
    CeilingUntargetableEffectHandle.Invalidate();
}

void UASBossSpiderCeilingSlamAbility::StopAIMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || bMovementModeChanged)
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

void UASBossSpiderCeilingSlamAbility::RestoreAIFacing()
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

void UASBossSpiderCeilingSlamAbility::RestoreCharacterMovement()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UCharacterMovementComponent* Movement = Monster ? Monster->GetCharacterMovement() : nullptr;
    if (Movement && bMovementModeChanged)
    {
        Movement->SetMovementMode(PreviousMovementMode, PreviousCustomMovementMode);
        bMovementModeChanged = false;
    }
}
