#include "GAS/Characters/Enemies/Abilities/ASBossSpiderMeleeAbility.h"

#include "AIController.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterTargetingComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Components/CapsuleComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"
#include "Skills/ASSkillEventNotify.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	float GetMeleeCapsuleRadius(const AActor& Actor)
	{
		const ACharacter* Character = Cast<ACharacter>(&Actor);
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		return Capsule ? Capsule->GetScaledCapsuleRadius() : 0.0f;
	}
}

UASBossSpiderMeleeAbility::UASBossSpiderMeleeAbility()
{
	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_Melee);
	SetAssetTags(AssetTagsToSet);
	TrailCueTag = ASBossSpiderPresentationTags::Melee_Light_Trail;
	ImpactCueTag = ASBossSpiderPresentationTags::Melee_Light_Impact;
}

void UASBossSpiderMeleeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
	FASBossSpiderMeleeConfig ConfigSnapshot;
	FASMonsterPatternEntry PatternSnapshot;
	if (!IsValid(Monster) || !IsValid(Target)
		|| !ResolveMeleeConfig(ConfigSnapshot, PatternSnapshot))
	{
		FinishComboStep(true);
		return;
	}

	float HitNotifyDelay = 0.0f;
	if (!ResolveHitNotifyDelay(ConfigSnapshot.MontagePlayRate, HitNotifyDelay))
	{
		UE_LOG(LogTemp, Error,
			TEXT("[BossSpiderMelee] Montage %s has no AS Skill Event Notify for %s."),
			*GetNameSafe(AnimMontage), *ASGameplayTags::Event_Skill_Hit.GetTag().ToString());
		FinishComboStep(true);
		return;
	}

	if (!IsTargetInActivationRange(*Monster, *Target, PatternSnapshot))
	{
		FinishComboStep(true);
		return;
	}

	const float MinimumLockLeadTime = FMath::Max(0.0f, ConfigSnapshot.MinimumFacingLockLeadTime);
	const float MaximumSafeTrackingDuration = FMath::Max(0.0f,
		HitNotifyDelay - MinimumLockLeadTime - 0.02f);
	if (ConfigSnapshot.FacingTrackingDuration > MaximumSafeTrackingDuration)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderMelee] Clamped unsafe facing tracking time. Montage=%s Configured=%.3f Resolved=%.3f HitDelay=%.3f MinimumLead=%.3f."),
			*GetNameSafe(AnimMontage), ConfigSnapshot.FacingTrackingDuration,
			MaximumSafeTrackingDuration, HitNotifyDelay, MinimumLockLeadTime);
		ConfigSnapshot.FacingTrackingDuration = MaximumSafeTrackingDuration;
	}

	const FVector InitialFacing =
		(Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (InitialFacing.IsNearlyZero() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishComboStep(true);
		return;
	}

	ActiveConfig = ConfigSnapshot;
	LockedTarget = Target;
	LockedFacing = InitialFacing;
	ResolvedHitNotifyDelay = HitNotifyDelay;
	bHasActiveConfig = true;
	bFacingLocked = false;
	bHitApplied = false;
	FacingLockedWorldTime = 0.0;
	bCleanupComplete = false;
	StopAIMovement();
	UpdateTrackingFacing();

	HitEventTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, ASGameplayTags::Event_Skill_Hit, nullptr, true, true);
	if (!HitEventTask)
	{
		CancelMelee();
		return;
	}
	HitEventTask->EventReceived.AddDynamic(this, &ThisClass::HandleMeleeHitEvent);
	HitEventTask->ReadyForActivation();

	UWorld* World = Monster->GetWorld();
	if (!World)
	{
		CancelMelee();
		return;
	}
	if (!PlayPresentationMontage(AnimMontage,
		FMath::Max(0.01f, ActiveConfig.MontagePlayRate), MontageStartSection))
	{
		CancelMelee();
		return;
	}

	if (ActiveConfig.FacingTrackingDuration <= 0.0f)
	{
		LockFacing();
	}
	else
	{
		World->GetTimerManager().SetTimer(FacingUpdateTimerHandle, this,
			&ThisClass::UpdateTrackingFacing,
			FMath::Max(0.005f, ActiveConfig.FacingUpdateInterval), true);
		World->GetTimerManager().SetTimer(FacingLockTimerHandle, this,
			&ThisClass::LockFacing, ActiveConfig.FacingTrackingDuration, false);
	}

	World->GetTimerManager().SetTimer(HitTimeoutTimerHandle, this,
		&ThisClass::HandleHitTimeout,
		FMath::Max(ResolvedHitNotifyDelay + 0.25f, ActiveConfig.MaxHitWaitTime), false);

	OnBasicMeleeStarted();
}

void UASBossSpiderMeleeAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool bReplicatedEndAbility, const bool bWasCancelled)
{
	CleanupMelee(bWasCancelled);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

bool UASBossSpiderMeleeAbility::ResolveMeleeConfig(FASBossSpiderMeleeConfig& OutConfig,
	FASMonsterPatternEntry& OutPattern) const
{
	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* CurrentSpec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !CurrentSpec)
	{
		return false;
	}

	for (const FGameplayTag& PatternId : CurrentSpec->DynamicAbilityTags)
	{
		FASMonsterPatternEntry Pattern;
		if (!Definition->PatternSet->ResolvePatternConfig(PatternId, Pattern))
		{
			continue;
		}

		if (const FASBossSpiderMeleeConfig* Config =
			Pattern.RuntimeConfig.GetPtr<FASBossSpiderMeleeConfig>())
		{
			OutConfig = *Config;
			OutPattern = Pattern;
			return true;
		}
	}

	return false;
}

bool UASBossSpiderMeleeAbility::ResolveHitNotifyDelay(const float PlayRate,
	float& OutHitNotifyDelay) const
{
	OutHitNotifyDelay = 0.0f;
	if (!AnimMontage)
	{
		return false;
	}

	float MontageStartTime = 0.0f;
	if (!MontageStartSection.IsNone())
	{
		const int32 SectionIndex = AnimMontage->GetSectionIndex(MontageStartSection);
		if (SectionIndex == INDEX_NONE)
		{
			return false;
		}

		float MontageEndTime = 0.0f;
		AnimMontage->GetSectionStartAndEndTime(SectionIndex, MontageStartTime, MontageEndTime);
	}

	float EarliestHitNotifyTime = MAX_flt;
	for (const FAnimNotifyEvent& NotifyEvent : AnimMontage->Notifies)
	{
		const UASSkillEventNotify* SkillEventNotify = Cast<UASSkillEventNotify>(NotifyEvent.Notify);
		if (!SkillEventNotify
			|| !SkillEventNotify->GetEventTag().MatchesTagExact(ASGameplayTags::Event_Skill_Hit))
		{
			continue;
		}

		const float NotifyTime = NotifyEvent.GetTriggerTime();
		if (NotifyTime + KINDA_SMALL_NUMBER >= MontageStartTime)
		{
			EarliestHitNotifyTime = FMath::Min(EarliestHitNotifyTime, NotifyTime);
		}
	}

	if (EarliestHitNotifyTime == MAX_flt)
	{
		return false;
	}

	const float EffectivePlayRate = FMath::Abs(PlayRate * AnimMontage->RateScale);
	OutHitNotifyDelay = (EarliestHitNotifyTime - MontageStartTime)
		/ FMath::Max(0.01f, EffectivePlayRate);
	return OutHitNotifyDelay > KINDA_SMALL_NUMBER;
}

bool UASBossSpiderMeleeAbility::IsTargetInActivationRange(const AASMonsterCharacter& Monster,
	const AActor& Target, const FASMonsterPatternEntry& Pattern) const
{
	const float SurfaceDistance = FMath::Max(0.0f,
		FVector::Dist2D(Monster.GetActorLocation(), Target.GetActorLocation())
		- GetMeleeCapsuleRadius(Monster) - GetMeleeCapsuleRadius(Target));
	const float MinRange = FMath::Max(0.0f, Pattern.MinRange);
	float MaxRange = FMath::Max(MinRange, Pattern.MaxRange);
	if (Pattern.MaxGuaranteedTargetSurfaceDistance > 0.0f)
	{
		MaxRange = FMath::Min(MaxRange, Pattern.MaxGuaranteedTargetSurfaceDistance);
	}

	return SurfaceDistance >= MinRange && SurfaceDistance <= MaxRange;
}

void UASBossSpiderMeleeAbility::UpdateTrackingFacing()
{
	if (!IsActive() || !bHasActiveConfig || bFacingLocked)
	{
		return;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const AActor* Target = LockedTarget.Get();
	if (!IsValid(Monster) || !IsValid(Target))
	{
		return;
	}

	const FVector DesiredFacing =
		(Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (!DesiredFacing.IsNearlyZero())
	{
		Monster->RotateTowardFacing(DesiredFacing, FMath::Max(0.0f, ActiveConfig.FacingTurnRate));
	}
}

void UASBossSpiderMeleeAbility::LockFacing()
{
	if (!IsActive() || !bHasActiveConfig || bFacingLocked)
	{
		return;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster))
	{
		CancelMelee();
		return;
	}

	if (UWorld* World = Monster->GetWorld())
	{
		World->GetTimerManager().ClearTimer(FacingUpdateTimerHandle);
		World->GetTimerManager().ClearTimer(FacingLockTimerHandle);
		FacingLockedWorldTime = World->GetTimeSeconds();
	}

	const FVector CurrentForward = Monster->GetActorForwardVector().GetSafeNormal2D();
	if (!CurrentForward.IsNearlyZero())
	{
		LockedFacing = CurrentForward;
	}
	bFacingLocked = true;
	OnBasicMeleeFacingLocked();

	// Montage Notify의 저장 시각과 실제 GameplayEvent 도달 시각이 일치하지 않을 수 있으므로,
	// Trail은 예측 Notify 시각이 아니라 확정된 방향 고정과 최소 회피시간을 기준으로 예약한다.
	if (TrailCueTag.IsValid() && TrailDuration > 0.0f)
	{
		const float TrailStartAfterLock = FMath::Max(0.0f,
			ActiveConfig.MinimumFacingLockLeadTime - FMath::Max(0.0f, TrailLeadTime));
		if (TrailStartAfterLock <= 0.0f)
		{
			StartMeleeTrailPresentation();
		}
		else if (UWorld* World = Monster->GetWorld())
		{
			World->GetTimerManager().SetTimer(TrailStartTimerHandle, this,
				&ThisClass::StartMeleeTrailPresentation, TrailStartAfterLock, false);
		}
	}
}

void UASBossSpiderMeleeAbility::StartMeleeTrailPresentation()
{
	if (!IsActive() || !bHasActiveConfig || !TrailCueTag.IsValid() || TrailDuration <= 0.0f)
	{
		return;
	}

	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster))
	{
		return;
	}

	FGameplayCueParameters CueParameters;
	CueParameters.Location = Monster->GetActorLocation();
	CueParameters.Normal = bFacingLocked ? LockedFacing : Monster->GetActorForwardVector().GetSafeNormal2D();
	CueParameters.RawMagnitude = FMath::Max(0.0f, TrailDuration);
	AddPresentationCue(TrailCueTag, CueParameters);
	UE_LOG(LogTemp, Log,
		TEXT("[BossSpiderMeleeVFX] Trail requested. Ability=%s Cue=%s Duration=%.3f"),
		*GetNameSafe(GetClass()), *TrailCueTag.ToString(), TrailDuration);

	Monster->GetWorldTimerManager().SetTimer(TrailStopTimerHandle, this,
		&ThisClass::StopMeleeTrailPresentation, TrailDuration, false);
}

void UASBossSpiderMeleeAbility::StopMeleeTrailPresentation()
{
	if (TrailCueTag.IsValid())
	{
		RemovePresentationCue(TrailCueTag);
	}
}

void UASBossSpiderMeleeAbility::ExecuteMeleeImpactPresentation(AActor& HitActor)
{
	if (!ImpactCueTag.IsValid())
	{
		return;
	}

	FGameplayCueParameters CueParameters;
	CueParameters.Location = HitActor.GetActorLocation();
	CueParameters.Normal = LockedFacing;
	CueParameters.RawMagnitude = 1.0f;
	ExecutePresentationCue(ImpactCueTag, CueParameters);
	UE_LOG(LogTemp, Log,
		TEXT("[BossSpiderMeleeVFX] Impact requested. Ability=%s Cue=%s Target=%s Location=%s"),
		*GetNameSafe(GetClass()), *ImpactCueTag.ToString(), *GetNameSafe(&HitActor),
		*CueParameters.Location.ToCompactString());
}

void UASBossSpiderMeleeAbility::HandleMeleeHitEvent(FGameplayEventData Payload)
{
	(void)Payload;
	if (!IsActive() || !bHasActiveConfig || bHitApplied)
	{
		return;
	}

	if (!bFacingLocked)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderMelee] Event.Skill.Hit arrived before facing lock for %s. Cancelling the unsafe hit."),
			*GetNameSafe(GetClass()));
		CancelMelee();
		return;
	}

	const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	const double LockedDuration = World ? World->GetTimeSeconds() - FacingLockedWorldTime : 0.0;
	if (!World || LockedDuration + KINDA_SMALL_NUMBER < ActiveConfig.MinimumFacingLockLeadTime)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[BossSpiderMelee] Event.Skill.Hit arrived %.3fs after facing lock; %.3fs is required. Cancelling the unsafe hit."),
			LockedDuration, ActiveConfig.MinimumFacingLockLeadTime);
		CancelMelee();
		return;
	}

	bHitApplied = true;
	if (AASMonsterCharacter* MutableMonster = Cast<AASMonsterCharacter>(GetOwnerCharacter()))
	{
		if (UWorld* MutableWorld = MutableMonster->GetWorld())
		{
			MutableWorld->GetTimerManager().ClearTimer(HitTimeoutTimerHandle);
		}
	}
	if (HitEventTask)
	{
		HitEventTask->EndTask();
		HitEventTask = nullptr;
	}
	OnBasicMeleeAttackFrame();
	const TArray<AActor*> HitActors = ApplyMeleeHit();
	if (!HitActors.IsEmpty())
	{
		OnBasicMeleeHit();
		for (AActor* HitActor : HitActors)
		{
			if (IsValid(HitActor))
			{
				ExecuteMeleeImpactPresentation(*HitActor);
				OnBasicMeleeConfirmedHit(HitActor, HitActor->GetActorLocation());
			}
		}
	}
	BeginRecovery();
}

void UASBossSpiderMeleeAbility::HandleHitTimeout()
{
	if (!IsActive() || bHitApplied)
	{
		return;
	}

	UE_LOG(LogTemp, Warning,
		TEXT("[BossSpiderMelee] Event.Skill.Hit was not received before the safety timeout for %s."),
		*GetNameSafe(GetClass()));
	CancelMelee();
}

TArray<AActor*> UASBossSpiderMeleeAbility::ApplyMeleeHit()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!IsValid(Monster) || !CombatTargets || !bFacingLocked)
	{
		return {};
	}

	const FVector AttackOrigin = Monster->GetActorLocation()
		+ LockedFacing * ActiveConfig.AttackOriginForwardOffset;
	FGameplayEffectSpecHandle DamageSpec = MakeConfiguredDamageSpec();
	if (!DamageSpec.IsValid())
	{
		return {};
	}
	TArray<FGameplayEffectSpecHandle> EffectSpecs;
	EffectSpecs.Add(MoveTemp(DamageSpec));

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Cone;
	Query.SearchOrigin = AttackOrigin;
	Query.Direction = LockedFacing;
	Query.SearchRadius = FMath::Max(1.0f, ActiveConfig.HitRadius);
	Query.AngleDegrees = FMath::Clamp(ActiveConfig.HitAngleDegrees, 1.0f, 360.0f);
	Query.Instigator = Monster;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;

	FASCombatImpactContext ImpactContext;
	ImpactContext.Preset = ActiveConfig.ImpactPreset;
	ImpactContext.HitLocation = AttackOrigin;
	ImpactContext.HitDirection = LockedFacing;
	const FASCombatApplyResult Result = CombatTargets->ResolveAndApply(
		Query, MakeArrayView(EffectSpecs), ImpactContext);
	if (Result.ActorTargets.IsEmpty())
	{
		const AActor* Target = LockedTarget.Get();
		const FVector ToTarget = IsValid(Target)
			? (Target->GetActorLocation() - AttackOrigin).GetSafeNormal2D()
			: FVector::ZeroVector;
		const float TargetDistance = IsValid(Target)
			? FVector::Dist2D(Target->GetActorLocation(), AttackOrigin)
			: -1.0f;
		const float FacingDot = ToTarget.IsNearlyZero()
			? -1.0f
			: FVector::DotProduct(LockedFacing, ToTarget);
		UE_LOG(LogTemp, Log,
			TEXT("[BossSpiderMelee] Fixed cone resolved no target. Ability=%s Target=%s Distance=%.1f Radius=%.1f FacingDot=%.3f Angle=%.1f Origin=%s Facing=%s"),
			*GetNameSafe(GetClass()), *GetNameSafe(Target), TargetDistance,
			Query.SearchRadius, FacingDot, Query.AngleDegrees,
			*AttackOrigin.ToCompactString(), *LockedFacing.ToCompactString());
	}

	return Result.ActorTargets;
}

void UASBossSpiderMeleeAbility::BeginRecovery()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster) || !bHasActiveConfig)
	{
		CancelMelee();
		return;
	}

	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		FinishMelee();
		return;
	}

	Monster->GetWorldTimerManager().SetTimer(RecoveryTimerHandle, this,
		&ThisClass::FinishMelee, ActiveConfig.RecoveryTime, false);
}

void UASBossSpiderMeleeAbility::FinishMelee()
{
	if (IsActive())
	{
		FinishComboStep(false);
	}
}

void UASBossSpiderMeleeAbility::CancelMelee()
{
	if (IsActive())
	{
		FinishComboStep(true);
	}
}

void UASBossSpiderMeleeAbility::CleanupMelee(const bool bWasCancelled)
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
			World->GetTimerManager().ClearTimer(FacingUpdateTimerHandle);
			World->GetTimerManager().ClearTimer(FacingLockTimerHandle);
			World->GetTimerManager().ClearTimer(TrailStartTimerHandle);
			World->GetTimerManager().ClearTimer(TrailStopTimerHandle);
			World->GetTimerManager().ClearTimer(HitTimeoutTimerHandle);
			World->GetTimerManager().ClearTimer(RecoveryTimerHandle);
		}
	}

	if (HitEventTask)
	{
		HitEventTask->EndTask();
		HitEventTask = nullptr;
	}
	StopMeleeTrailPresentation();
	RestoreAIFacing();
	LockedTarget.Reset();
	FacingLockedWorldTime = 0.0;
	ResolvedHitNotifyDelay = 0.0f;
	bHasActiveConfig = false;
	bFacingLocked = false;
	bHitApplied = false;
	OnBasicMeleeFinished(bWasCancelled);
}

void UASBossSpiderMeleeAbility::StopAIMovement()
{
	AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster))
	{
		return;
	}

	if (AAIController* Controller = Cast<AAIController>(Monster->GetController()))
	{
		Controller->StopMovement();
		Controller->ClearFocus(EAIFocusPriority::Gameplay);
	}

	if (UCharacterMovementComponent* Movement = Monster->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}
}

void UASBossSpiderMeleeAbility::RestoreAIFacing()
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

FGameplayEffectSpecHandle UASBossSpiderMeleeAbility::MakeConfiguredDamageSpec() const
{
	if (!ActiveConfig.DamageEffectClass)
	{
		return FGameplayEffectSpecHandle();
	}

	FGameplayEffectSpecHandle DamageSpec =
		MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (!DamageSpec.IsValid())
	{
		return DamageSpec;
	}

	float AttackPower = 0.0f;
	if (const IAbilitySystemInterface* AbilitySystemOwner =
		Cast<IAbilitySystemInterface>(GetAvatarActorFromActorInfo()))
	{
		if (const UAbilitySystemComponent* AbilitySystemComponent =
			AbilitySystemOwner->GetAbilitySystemComponent())
		{
			AttackPower = AbilitySystemComponent->GetNumericAttribute(
				UASCombatAttributeSet::GetAttackPowerAttribute());
		}
	}

	const float Damage = FMath::Max(0.0f,
		ActiveConfig.BaseDamage + AttackPower * ActiveConfig.AttackPowerScale);
	DamageSpec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
	return DamageSpec;
}

