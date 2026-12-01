#include "MapSystem/Zone/Effects/ASZoneStrikeDamageEffect.h"

#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Skills/ASSkillTags.h"

UASZoneStrikeDamageEffect::UASZoneStrikeDamageEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo& HealthModifier = Modifiers.AddDefaulted_GetRef();
	HealthModifier.Attribute = UASHealthAttributeSet::GetHealthAttribute();
	HealthModifier.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat DamageMagnitude;
	DamageMagnitude.DataTag = ASGameplayTags::Data_Damage;
	HealthModifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(DamageMagnitude);
}
