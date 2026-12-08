#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossMeleeAbility.h"

#include "AIController.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossAudioTags.h"
#include "NativeGameplayTags.h"
#include "Skills/ASSkillTags.h"
#include "Skills/ASSkillEventNotify.h"
#include "TimerManager.h"

namespace ASHumanoidBossTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(BasicMelee, "Ability.Monster.Attack.HumanoidBoss.BasicMelee");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HeavyMelee, "Ability.Monster.Attack.HumanoidBoss.HeavyMelee");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(OneHand02, "Ability.Monster.Attack.HumanoidBoss.OneHand02");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(OneHand03, "Ability.Monster.Attack.HumanoidBoss.OneHand03");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TwoHand01, "Ability.Monster.Attack.HumanoidBoss.TwoHand01");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TwoHand02, "Ability.Monster.Attack.HumanoidBoss.TwoHand02");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TwoHandSweep, "Ability.Monster.Attack.HumanoidBoss.TwoHandSweep");
	FGameplayTag GetBasicMeleeTag() { return BasicMelee; }
	FGameplayTag GetHeavyMeleeTag() { return HeavyMelee; }
	FGameplayTag GetPhaseMeleeTag(bool bTwoHanded, int32 Variant)
	{
		if (bTwoHanded) return Variant == 1 ? FGameplayTag(TwoHand01) : Variant == 2 ? FGameplayTag(TwoHand02) : FGameplayTag();
		return Variant == 1 ? FGameplayTag(BasicMelee) : Variant == 2 ? FGameplayTag(OneHand02) : Variant == 3 ? FGameplayTag(OneHand03) : FGameplayTag();
	}
	FGameplayTag GetPhaseSweepTag(bool bTwoHanded) { return bTwoHanded ? FGameplayTag(TwoHandSweep) : FGameplayTag(HeavyMelee); }
}

bool UASHumanoidBossMeleeAbility::ResolveHitDelay(float& OutDelay) const
{
	OutDelay = ActiveConfig.WindupTime;
	if (!ActiveConfig.bUseMontageHitTiming) return true;
	const TArray<float> HitTimes = GetMontageHitTimes(AnimMontage);
	if (HitTimes.IsEmpty()) return false;
	OutDelay = HitTimes[0] /FMath::Max(0.01f, ActiveConfig.MontagePlayRate * FMath::Abs(AnimMontage->RateScale));
	return OutDelay > 0.0f;
}

bool UASHumanoidBossMeleeAbility::ResolveConfig(FASHumanoidBossMeleeConfig& OutConfig) const
{
	const auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	const auto* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !Spec) return false;
	for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (!Definition->PatternSet->ResolvePatternConfig(Tag, Entry) || !Entry.bEnabled) continue;
		if (const auto* Config = Entry.RuntimeConfig.GetPtr<FASHumanoidBossMeleeConfig>(); Config && Config->IsValid())
		{
			OutConfig = *Config;
			return true;
		}
	}
	return false;
}

void UASHumanoidBossMeleeAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	AActor* Target = Monster && Monster->GetCombatComponent() ? Monster->GetCombatComponent()->GetRequestedPatternTarget() : nullptr;
	if (!HasSkillAuthority() || !Monster || !IsValid(Target) || !ResolveConfig(ActiveConfig))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	LockedFacing = (Target->GetActorLocation() - Monster->GetActorLocation()).GetSafeNormal2D();
	if (LockedFacing.IsNearlyZero()) LockedFacing = Monster->GetActorForwardVector();
	Monster->SetActorRotation(LockedFacing.Rotation());
	LockedAttackOrigin = Monster->GetActorLocation();
	if (AAIController* AI = Cast<AAIController>(Monster->GetController())) AI->StopMovement();
	if (!ResolveHitDelay(WindupDuration))
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBoss] Missing Event.Skill.Hit montage timing: %s"), *GetNameSafe(GetClass()));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const auto* Phase = Monster->FindComponentByClass<UASHumanoidBossPhaseComponent>();
	WindupScale = ActiveConfig.WindupTimeScaleOverride > 0 ? ActiveConfig.WindupTimeScaleOverride : Phase ? Phase->GetAttackWindupScale() : 1;
	WindupDuration *= WindupScale;
	bHitApplied = false;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

void UASHumanoidBossMeleeAbility::StartWindupPresentation()
{
	if (auto* Phase = GetOwnerCharacter()->FindComponentByClass<UASHumanoidBossPhaseComponent>()) Phase->StopForAttackWindup();
	PlayVfxCues(WindupCues, GetOwnerCharacter()->GetActorLocation(), LockedFacing, 0.0f);
	PlaySwingTrail(WindupDuration);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Melee_WindupVoice);
	PlayPresentationAudio(ASHumanoidBossAudioTags::Melee_Swing, FVector::ZeroVector, WindupDuration);
	if (AnimMontage && !PlayPresentationMontage(AnimMontage, ActiveConfig.MontagePlayRate / WindupScale))
	{
		UE_LOG(LogTemp, Warning, TEXT("[HumanoidBoss] Could not play attack montage: %s"), *GetNameSafe(AnimMontage));
	}
}

bool UASHumanoidBossMeleeAbility::GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const
{
	OutTelegraph.Shape = EASMonsterAttackIndicatorShape::Sector;
	OutTelegraph.Origin = LockedAttackOrigin;
	OutTelegraph.Direction = LockedFacing;
	OutTelegraph.Radius = ActiveConfig.HitRadius;
	OutTelegraph.AngleDegrees = ActiveConfig.HitAngleDegrees;
	return true;
}

bool UASHumanoidBossMeleeAbility::ExecuteTelegraphedPattern()
{
	auto* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
	UWorld* World = Monster ? Monster->GetWorld() : nullptr;
	auto* Targets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (bHitApplied || !Targets || !Monster) return true;
	bHitApplied = true;
	PlayPresentationAudio(ASHumanoidBossAudioTags::Melee_Impact, LockedAttackOrigin);
	float RecoveryRate = ActiveConfig.MontagePlayRate;
	if (ActiveConfig.bFitRecoveryMontageToTime && AnimMontage)
	{
		float HitDelay = 0;
		if (ResolveHitDelay(HitDelay))
		{
			const float Scale = FMath::Max(0.01f, FMath::Abs(AnimMontage->RateScale));
			const float Remaining = AnimMontage->GetPlayLength() - HitDelay * ActiveConfig.MontagePlayRate * Scale;
			RecoveryRate = FMath::Max(0.01f, Remaining / (ActiveConfig.RecoveryTime * Scale));
		}
	}
	GetAbilitySystemComponentFromActorInfo()->CurrentMontageSetPlayRate(RecoveryRate);
	FGameplayEffectSpecHandle Damage = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (!Damage.IsValid()) return true;
	const float AttackPower = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute());
	Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -FMath::Max(0.0f, ActiveConfig.BaseDamage + AttackPower * ActiveConfig.AttackPowerScale));
	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Cone;
	Query.SearchOrigin = LockedAttackOrigin;
	Query.Direction = LockedFacing;
	Query.SearchRadius = ActiveConfig.HitRadius;
	Query.AngleDegrees = ActiveConfig.HitAngleDegrees;
	Query.Instigator = Monster;
	Query.bBroadphaseFromInstigatorFeet = true;
	Query.Domain = EASCombatTargetDomain::ActorOnly;
	Query.bCanHitPlayers = true;
	FASCombatImpactContext Impact;
	Impact.Preset = ActiveConfig.ImpactPreset;
	Impact.PlayerReactionDurationOverride = ActiveConfig.PlayerReactionDuration;
	Impact.HitLocation = Query.SearchOrigin;
	Impact.HitDirection = LockedFacing;
	const TArray<FGameplayEffectSpecHandle> Effects{ Damage };
	PlayVfxCues(HitCues, LockedAttackOrigin, LockedFacing, ActiveConfig.HitRadius);
	const FASCombatApplyResult Result = Targets->ResolveAndApply(Query, MakeArrayView(Effects), Impact);
	if (ActiveConfig.PlayerKnockbackSpeed > 0.0f)
	{
		for (AActor* Hit : Result.ActorTargets)
		{
			if (auto* Character = Cast<ACharacter>(Hit))
			{
				const FVector Direction = (Character->GetActorLocation() - LockedAttackOrigin).GetSafeNormal2D();
				Character->LaunchCharacter(Direction * ActiveConfig.PlayerKnockbackSpeed + FVector(0, 0, 50), true, false);
			}
		}
	}
	if (ActiveConfig.RecoveryTime <= 0.0f) return true;
	World->GetTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery, ActiveConfig.RecoveryTime, false);
	return false;
}

void UASHumanoidBossMeleeAbility::FinishRecovery()
{
	if (IsActive()) FinishPattern(false);
}

void UASHumanoidBossMeleeAbility::EndPattern(bool bWasCancelled)
{
	if (ActiveConfig.bFitRecoveryMontageToTime) StopPresentationMontage(0.0f);
	if (ACharacter* Character = GetOwnerCharacter()) Character->GetWorldTimerManager().ClearTimer(RecoveryTimer);
}

