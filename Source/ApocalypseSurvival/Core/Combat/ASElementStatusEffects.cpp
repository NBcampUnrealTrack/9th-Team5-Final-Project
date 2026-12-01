#include "Core/Combat/ASElementStatusEffects.h"

#include "Core/Combat/ASElementTags.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Skills/ASSkillTags.h"

UASElementStatusEffectBase::UASElementStatusEffectBase()
{
	// 실제 지속 시간은 적용할 때 Spec.SetDuration으로 정한다. 기본값은 안전용 1초.
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(1.0f));
}

void UASElementStatusEffectBase::SetupStatus(const FGameplayTag& StatusTag, const FGameplayTag& CueTag)
{
	InheritableOwnedTagsContainer.AddTag(StatusTag);
	if (CueTag.IsValid())
	{
		GameplayCues.Add(FGameplayEffectCue(CueTag, 1.0f, 1.0f));
	}
}

UASElementBurnEffect::UASElementBurnEffect()
{
	SetupStatus(ASGameplayTags::Debuff_Element_Burn, ASGameplayTags::GameplayCue_Element_Burn);

	Period = FScalableFloat(1.0f);
	bExecutePeriodicEffectOnApplication = false;

	FGameplayModifierInfo& HealthModifier = Modifiers.AddDefaulted_GetRef();
	HealthModifier.Attribute = UASHealthAttributeSet::GetHealthAttribute();
	HealthModifier.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat DamageMagnitude;
	DamageMagnitude.DataTag = ASGameplayTags::Data_Damage;
	HealthModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(DamageMagnitude);
}

UASElementFrozenEffect::UASElementFrozenEffect()
{
	SetupStatus(ASGameplayTags::Debuff_Element_Frozen, ASGameplayTags::GameplayCue_Element_Frozen);
}

UASElementMarkedEffect::UASElementMarkedEffect()
{
	SetupStatus(ASGameplayTags::Debuff_Element_Marked, ASGameplayTags::GameplayCue_Element_Marked);
}

UASElementWeakenedEffect::UASElementWeakenedEffect()
{
	SetupStatus(ASGameplayTags::Debuff_Element_Weakened, ASGameplayTags::GameplayCue_Element_Weakened);
}

UASElementFreezeCooldownEffect::UASElementFreezeCooldownEffect()
{
	SetupStatus(ASGameplayTags::Cooldown_Element_Freeze, FGameplayTag());
}

UASAmmoSlowEffect::UASAmmoSlowEffect()
{
	FGameplayModifierInfo& Slow = Modifiers.AddDefaulted_GetRef();
	Slow.Attribute = UASCombatAttributeSet::GetMoveSpeedAttribute();
	Slow.ModifierOp = EGameplayModOp::Multiplicitive;
	FSetByCallerFloat Multiplier;
	Multiplier.DataTag = ASGameplayTags::Data_AmmoSlowMultiplier;
	Slow.ModifierMagnitude = FGameplayEffectModifierMagnitude(Multiplier);
}
