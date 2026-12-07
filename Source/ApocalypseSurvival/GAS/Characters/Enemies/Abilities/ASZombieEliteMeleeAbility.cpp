#include "GAS/Characters/Enemies/Abilities/ASZombieEliteMeleeAbility.h"

#include "AbilitySystemComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

bool UASZombieEliteMeleeAbility::ResolveConfig()
{
	const AASZombieEliteCharacter* Monster = Cast<AASZombieEliteCharacter>(GetOwnerCharacter());
	const UASMonsterDefinition* Definition = Monster ? Monster->GetMonsterDefinition() : nullptr;
	const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
	if (!Definition || !Definition->PatternSet || !Spec)
	{
		return false;
	}

	for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags())
	{
		FASMonsterPatternEntry Entry;
		if (Definition->PatternSet->ResolvePatternConfig(Tag, Entry) && Entry.bEnabled)
		{
			if (const auto* Config = Entry.RuntimeConfig.GetPtr<FASZombieEliteMeleeConfig>())
			{
				ActiveConfig = *Config;
				return ActiveConfig.DamageEffectClass != nullptr;
			}
		}
	}
	return false;
}

void UASZombieEliteMeleeAbility::BeginPatternWindup()
{
	if (!ResolveConfig())
	{
		FinishPattern(true);
		return;
	}
	WindupDuration = ActiveConfig.WindupTime;
	PlayPresentationMontage(ActiveConfig.Montage);
	ExecutePresentationCue(ActiveConfig.CueTag, FGameplayCueParameters());
}

bool UASZombieEliteMeleeAbility::ExecutePatternEffect()
{
	ACharacter* Monster = GetOwnerCharacter();
	auto* Targets = Monster->GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	FGameplayEffectSpecHandle Damage = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (Targets && Damage.IsValid())
	{
		const float AttackPower = GetAbilitySystemComponentFromActorInfo()->GetNumericAttribute(
			UASCombatAttributeSet::GetAttackPowerAttribute());
		Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -FMath::Max(0.0f, AttackPower));

		FASCombatTargetQuery Query;
		Query.Shape = EASCombatTargetShape::Cone;
		Query.Domain = EASCombatTargetDomain::ActorOnly;
		Query.Instigator = Monster;
		Query.SearchOrigin = Monster->GetActorLocation();
		Query.SearchRadius = ActiveConfig.HitRadius;
		Query.AngleDegrees = ActiveConfig.HitAngleDegrees;
		Query.Direction = Monster->GetActorForwardVector();
		Query.bCanHitPlayers = true;
		Query.bBroadphaseFromInstigatorFeet = true;

		FASCombatImpactContext Impact;
		Impact.Preset = ActiveConfig.ImpactPreset;
		Impact.HitDirection = Query.Direction;
		const FGameplayEffectSpecHandle Effects[] = {Damage};
		Targets->ResolveAndApply(Query, MakeArrayView(Effects), Impact);
	}

	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		return true;
	}
	Monster->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery,
		ActiveConfig.RecoveryTime, false);
	return false;
}

void UASZombieEliteMeleeAbility::EndPattern(bool)
{
	if (ACharacter* Monster = GetOwnerCharacter())
	{
		Monster->GetWorldTimerManager().ClearTimer(RecoveryTimer);
	}
}

void UASZombieEliteMeleeAbility::FinishRecovery()
{
	FinishPattern(false);
}
