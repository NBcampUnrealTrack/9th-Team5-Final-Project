#include "GAS/Effects/ASHealGameplayEffect.h"

#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "Skills/ASSkillTags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASHealGameplayEffect)

UASHealGameplayEffect::UASHealGameplayEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;

	//Health += Data.Heal (최대 체력 초과분은 ASHealthAttributeSet이 잘라냄)
	FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
	Modifier.Attribute = UASHealthAttributeSet::GetHealthAttribute();
	Modifier.ModifierOp = EGameplayModOp::Additive;

	FSetByCallerFloat Magnitude;
	Magnitude.DataTag = ASGameplayTags::Data_Heal;
	Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
}
