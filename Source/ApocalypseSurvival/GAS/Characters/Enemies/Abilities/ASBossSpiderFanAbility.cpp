#include "GAS/Characters/Enemies/Abilities/ASBossSpiderFanAbility.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
    const FName FanAttackOriginSocketName(TEXT("VFX_Mouth"));

    float GetFanActorCapsuleRadius(const AActor& Actor)
    {
        const ACharacter* Character = Cast<ACharacter>(&Actor);
        const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
        return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
    }

    FVector GetFanAttackOriginBase(const AASMonsterCharacter& Monster)
    {
        const FVector ActorLocation = Monster.GetActorLocation();
        const USkeletalMeshComponent* Mesh = Monster.GetMesh();
        if (!IsValid(Mesh) || !Mesh->DoesSocketExist(FanAttackOriginSocketName))
        {
            return ActorLocation;
        }

        FVector Origin = Mesh->GetSocketLocation(FanAttackOriginSocketName);
        // Damage queries are 2D and the sector indicator must remain on the gameplay plane.
        Origin.Z = ActorLocation.Z;
        return Origin;
    }
}

void UASBossSpiderFanAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
    FASBossSpiderFanConfig ConfigSnapshot;
    FASMonsterPatternEntry PatternSnapshot;
    if (!IsValid(Monster) || !IsValid(Target)
        || !ResolveFanConfig(ConfigSnapshot, PatternSnapshot)
        || !IsTargetInActivationRange(*Monster, *Target, PatternSnapshot))
    {
        FinishComboStep(true);
        return;
    }

    const FVector InitialFacing = (Target->GetActorLocation() - GetFanAttackOriginBase(*Monster)).GetSafeNormal2D();
    if (InitialFacing.IsNearlyZero() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        FinishComboStep(true);
        return;
    }

    ActiveConfig = ConfigSnapshot;
    ActivePattern = PatternSnapshot;
    LockedTarget = Target;
    LockedFacing = InitialFacing;
    bHasActiveConfig = true;
    bStrikeEffectApplied = false;
    bCleanupComplete = false;
    StopAIMovement();
    UpdateFacing();
    LockedAttackOrigin = ResolveLockedAttackOrigin(*Monster);

    if (ActivePattern.FacingPolicy != EASMonsterPatternFacingPolicy::None)
    {
        Monster->GetWorldTimerManager().SetTimer(FacingTimerHandle, this, &ThisClass::UpdateFacing,
            FMath::Max(0.005f, ActiveConfig.FacingUpdateInterval), true);
    }

    SpawnFanIndicator();

    FGameplayCueParameters WindupCueParameters;
    WindupCueParameters.Location = LockedAttackOrigin;
    WindupCueParameters.Normal = LockedFacing;
    WindupCueParameters.RawMagnitude = ActiveConfig.WindupTime;
    AddPresentationCue(ASBossSpiderPresentationTags::Fan_Windup, WindupCueParameters);

    StartWindupPresentation();
    OnFanWindupStarted();
    if (ActiveConfig.WindupTime <= 0.0f)
    {
        BeginFanStrike();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(WindupTimerHandle, this, &ThisClass::BeginFanStrike,
        ActiveConfig.WindupTime, false);
}

void UASBossSpiderFanAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const bool bReplicatedEndAbility, const bool bWasCancelled)
{
    CleanupFan(bWasCancelled);
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASBossSpiderFanAbility::StartWindupPresentation()
{
    PlayPresentationMontage(WindupMontageSection);
}

void UASBossSpiderFanAbility::StartActionPresentation()
{
    JumpPresentationMontageSection(ActionMontageSection);
}

bool UASBossSpiderFanAbility::ResolveFanConfig(FASBossSpiderFanConfig& OutConfig,
    FASMonsterPatternEntry& OutPattern) const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
    const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
    if (!Definition || !Definition->PatternSet || !CurrentSpec)
    {
        return false;
    }

    for (const FGameplayTag& PatternId : CurrentSpec->GetDynamicSpecSourceTags())
    {
        FASMonsterPatternEntry Pattern;
        if (!Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
        {
            continue;
        }

        if (const FASBossSpiderFanConfig* Config = Pattern.RuntimeConfig.GetPtr<FASBossSpiderFanConfig>())
        {
            OutConfig = *Config;
            OutPattern = Pattern;
            return true;
        }
    }

    return false;
}

bool UASBossSpiderFanAbility::IsTargetInActivationRange(const AASMonsterCharacter& Monster,
    const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
    const float SurfaceDistance = FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
        - GetFanActorCapsuleRadius(Monster) - GetFanActorCapsuleRadius(Target);
    const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
    float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
    if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
    {
        MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
    }

    return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

void UASBossSpiderFanAbility::BeginFanStrike()
{
    if (!IsActive() || !bHasActiveConfig)
    {
        CancelFan();
        return;
    }

    DestroyFanIndicator();
    UpdateFacing();
    StartActionPresentation();

    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster))
    {
        CancelFan();
        return;
    }

    RemovePresentationCue(ASBossSpiderPresentationTags::Fan_Windup);

    FGameplayCueParameters SprayCueParameters;
    SprayCueParameters.Location = LockedAttackOrigin;
    SprayCueParameters.Normal = LockedFacing;
    SprayCueParameters.RawMagnitude = ActiveConfig.SectorRadius;
    SprayCueParameters.NormalizedMagnitude = FMath::Clamp(ActiveConfig.SectorAngleDegrees / 360.0f, 0.0f, 1.0f);
    ExecutePresentationCue(ASBossSpiderPresentationTags::Fan_Spray, SprayCueParameters);

    const float ActionDuration = FMath::Max(0.0f, ActiveConfig.ActionDuration);
    const float HitDelay = FMath::Clamp(ActiveConfig.ActionHitDelay, 0.0f, ActionDuration);
    if (HitDelay <= 0.0f)
    {
        ApplyFanStrikeEffect();
    }
    else
    {
        Monster->GetWorldTimerManager().SetTimer(ActionHitTimerHandle, this,
            &ThisClass::ApplyFanStrikeEffect, HitDelay, false);
    }

    if (ActionDuration <= 0.0f)
    {
        BeginRecovery();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(ActionDurationTimerHandle, this,
        &ThisClass::BeginRecovery, ActionDuration, false);
}

void UASBossSpiderFanAbility::ApplyFanStrikeEffect()
{
    if (!IsActive() || !bHasActiveConfig || bStrikeEffectApplied)
    {
        return;
    }

    bStrikeEffectApplied = true;
    ApplyFanDamage();

    FGameplayCueParameters CueParameters;
    CueParameters.Location = LockedAttackOrigin;
    CueParameters.Normal = LockedFacing;
    CueParameters.RawMagnitude = ActiveConfig.SectorRadius;
    CueParameters.NormalizedMagnitude = FMath::Clamp(ActiveConfig.SectorAngleDegrees / 360.0f, 0.0f, 1.0f);
    ExecutePresentationCue(ASBossSpiderPresentationTags::Fan_Impact, CueParameters);

    OnFanStrike();
}

void UASBossSpiderFanAbility::BeginRecovery()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || !bHasActiveConfig)
    {
        CancelFan();
        return;
    }

    if (ActiveConfig.RecoveryTime <= 0.0f)
    {
        FinishFan();
        return;
    }

    Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this, &ThisClass::FinishFan,
        ActiveConfig.RecoveryTime, false);
}

void UASBossSpiderFanAbility::FinishFan()
{
    if (IsActive())
    {
        FinishComboStep(false);
    }
}

void UASBossSpiderFanAbility::CancelFan()
{
    if (IsActive())
    {
        FinishComboStep(true);
    }
}

void UASBossSpiderFanAbility::CleanupFan(const bool bWasCancelled)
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
            World->GetTimerManager().ClearTimer(WindupTimerHandle);
            World->GetTimerManager().ClearTimer(ActionHitTimerHandle);
            World->GetTimerManager().ClearTimer(ActionDurationTimerHandle);
            World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
            World->GetTimerManager().ClearTimer(FacingTimerHandle);
        }
    }

    DestroyFanIndicator();
    RestoreCharacterMovement();
    RestoreAIFacing();
    LockedTarget.Reset();
    LockedAttackOrigin = FVector::ZeroVector;
    bHasActiveConfig = false;
    bStrikeEffectApplied = false;
    OnFanFinished(bWasCancelled);
}

void UASBossSpiderFanAbility::UpdateFacing()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    if (!IsValid(Monster) || ActivePattern.FacingPolicy == EASMonsterPatternFacingPolicy::None)
    {
        return;
    }

    if (ActivePattern.FacingPolicy == EASMonsterPatternFacingPolicy::TrackTarget)
    {
        if (const AActor* Target = LockedTarget.Get())
        {
            const FVector FacingOrigin = LockedAttackOrigin.IsNearlyZero()
                ? GetFanAttackOriginBase(*Monster)
                : LockedAttackOrigin;
            const FVector TargetFacing = (Target->GetActorLocation() - FacingOrigin).GetSafeNormal2D();
            if (!TargetFacing.IsNearlyZero())
            {
                LockedFacing = TargetFacing;
            }
        }
    }

    Monster->RotateTowardFacing(LockedFacing);
    if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
    {
        // Indicator는 실제 피해 Query가 사용하는 LockedFacing을 표시해야 한다.
        Indicator->SetActorRotation(LockedFacing.Rotation());
    }
}

FVector UASBossSpiderFanAbility::ResolveLockedAttackOrigin(const AASMonsterCharacter& Monster) const
{
    return GetFanAttackOriginBase(Monster) + LockedFacing * ActiveConfig.AttackOriginForwardOffset;
}

void UASBossSpiderFanAbility::StopAIMovement()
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

void UASBossSpiderFanAbility::RestoreAIFacing()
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

void UASBossSpiderFanAbility::RestoreCharacterMovement()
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

void UASBossSpiderFanAbility::SpawnFanIndicator()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    if (!World || !ActiveConfig.IndicatorClass)
    {
        return;
    }

    const FTransform SpawnTransform(LockedFacing.Rotation(), LockedAttackOrigin);
    AASMonsterAttackIndicatorActor* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
        ActiveConfig.IndicatorClass, SpawnTransform, Monster, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Indicator)
    {
        return;
    }

    Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Sector, ActiveConfig.SectorRadius, 0.0f, 0.0f,
        ActiveConfig.WindupTime, ActiveConfig.SectorAngleDegrees);
    Indicator->FinishSpawning(SpawnTransform);
    ActiveIndicator = Indicator;
}

void UASBossSpiderFanAbility::DestroyFanIndicator()
{
    if (AASMonsterAttackIndicatorActor* Indicator = ActiveIndicator.Get())
    {
        Indicator->Destroy();
    }
    ActiveIndicator.Reset();
}

void UASBossSpiderFanAbility::ApplyFanDamage()
{
    AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    UWorld* World = Monster ? Monster->GetWorld() : nullptr;
    UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
    if (!CombatTargets || !IsValid(Monster))
    {
        return;
    }

    TArray<FGameplayEffectSpecHandle> EffectSpecs;
    if (FGameplayEffectSpecHandle DamageSpec = MakeConfiguredDamageSpec(); DamageSpec.IsValid())
    {
        EffectSpecs.Add(MoveTemp(DamageSpec));
    }
    if (FGameplayEffectSpecHandle StatusSpec = MakeConfiguredStatusSpec(); StatusSpec.IsValid())
    {
        EffectSpecs.Add(MoveTemp(StatusSpec));
    }
    if (EffectSpecs.IsEmpty())
    {
        return;
    }

    FASCombatTargetQuery Query;
    Query.Shape = EASCombatTargetShape::Cone;
    Query.SearchOrigin = LockedAttackOrigin;
    Query.Direction = LockedFacing;
    Query.SearchRadius = FMath::Max(1.0f, ActiveConfig.SectorRadius);
    Query.AngleDegrees = FMath::Clamp(ActiveConfig.SectorAngleDegrees, 1.0f, 360.0f);
    Query.Instigator = Monster;
    Query.Domain = EASCombatTargetDomain::ActorOnly;
    Query.bCanHitPlayers = true;

    FASCombatImpactContext ImpactContext;
    ImpactContext.Preset = ActiveConfig.ImpactPreset;
    ImpactContext.HitLocation = LockedAttackOrigin;
    ImpactContext.HitDirection = LockedFacing;
    CombatTargets->ResolveAndApply(Query, MakeArrayView(EffectSpecs), ImpactContext);
}

FGameplayEffectSpecHandle UASBossSpiderFanAbility::MakeConfiguredDamageSpec() const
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

    const float Damage = FMath::Max(0.0f, ActiveConfig.BaseDamage + AttackPower * ActiveConfig.AttackPowerScale);
    DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
    return DamageSpec;
}

FGameplayEffectSpecHandle UASBossSpiderFanAbility::MakeConfiguredStatusSpec() const
{
    return ActiveConfig.OnHitStatusEffectClass
        ? MakeOutgoingGameplayEffectSpec(ActiveConfig.OnHitStatusEffectClass, GetAbilityLevel())
        : FGameplayEffectSpecHandle();
}
