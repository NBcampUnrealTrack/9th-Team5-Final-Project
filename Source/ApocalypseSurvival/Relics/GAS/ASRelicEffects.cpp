#include "Relics/GAS/ASRelicEffects.h"

#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Relics/ASRelicTags.h"
#include "Relics/GAS/ASRelicAttributeSet.h"

void UASRelicEffectBase::AddSetByCallerModifier(const FGameplayAttribute& Attribute, const FGameplayTag& DataTag)
{
	FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = Attribute;
	Modifier.ModifierOp = EGameplayModOp::Additive;
	FSetByCallerFloat Magnitude;
	Magnitude.DataTag = DataTag;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
}

void UASRelicEffectBase::MakeInfinite()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
}

void UASRelicEffectBase::MakeTimed()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(1.0f));
}

UASRelicEffect_DamageBonus::UASRelicEffect_DamageBonus()
{
	MakeInfinite();
	AddSetByCallerModifier(UASRelicAttributeSet::GetDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_DamageBonusTimed::UASRelicEffect_DamageBonusTimed()
{
	MakeTimed();
	AddSetByCallerModifier(UASRelicAttributeSet::GetDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_SkillDamageBonus::UASRelicEffect_SkillDamageBonus()
{
	MakeInfinite();
	AddSetByCallerModifier(UASRelicAttributeSet::GetSkillDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_FinisherDamageBonus::UASRelicEffect_FinisherDamageBonus()
{
	MakeInfinite();
	AddSetByCallerModifier(UASRelicAttributeSet::GetFinisherDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_RestoreMana::UASRelicEffect_RestoreMana()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	AddSetByCallerModifier(UASPlayerAttributeSet::GetManaAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_FarDamage::UASRelicEffect_FarDamage()
{
	MakeInfinite();
	AddSetByCallerModifier(UASRelicAttributeSet::GetFarDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
	AddSetByCallerModifier(UASRelicAttributeSet::GetFarDamageRangeAttribute(), ASRelicTags::Data_Range);
}

UASRelicEffect_CloseDamage::UASRelicEffect_CloseDamage()
{
	MakeInfinite();
	AddSetByCallerModifier(UASRelicAttributeSet::GetCloseDamageBonusAttribute(), ASRelicTags::Data_Magnitude);
	AddSetByCallerModifier(UASRelicAttributeSet::GetCloseDamageRangeAttribute(), ASRelicTags::Data_Range);
}

UASRelicEffect_MoveSpeedTimed::UASRelicEffect_MoveSpeedTimed()
{
	MakeTimed();
	AddSetByCallerModifier(UASCombatAttributeSet::GetMoveSpeedAttribute(), ASRelicTags::Data_Magnitude);
}

UASRelicEffect_DamageReductionTimed::UASRelicEffect_DamageReductionTimed()
{
	MakeTimed();
	AddSetByCallerModifier(UASHealthAttributeSet::GetDamageReductionAttribute(), ASRelicTags::Data_Magnitude);
}
