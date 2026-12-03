#include "Modules/GAS/ASModuleStatEffect.h"

#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "NativeGameplayTags.h"
#include "AbilitySystemComponent.h"

namespace
{
UE_DEFINE_GAMEPLAY_TAG_STATIC(AttackPowerTag, "Data.Module.Stat.AttackPower");
UE_DEFINE_GAMEPLAY_TAG_STATIC(MaxHealthTag, "Data.Module.Stat.MaxHealth");
UE_DEFINE_GAMEPLAY_TAG_STATIC(MaxManaTag, "Data.Module.Stat.MaxMana");
UE_DEFINE_GAMEPLAY_TAG_STATIC(MaxStaminaTag, "Data.Module.Stat.MaxStamina");
UE_DEFINE_GAMEPLAY_TAG_STATIC(MoveSpeedTag, "Data.Module.Stat.MoveSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(DamageReductionTag, "Data.Module.Stat.DamageReduction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(BasicSkillCooldownReductionTag, "Data.Module.Stat.BasicSkillCooldownReduction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(ReviveTimeReductionTag, "Data.Module.Stat.ReviveTimeReduction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(CoreValueTag, "Data.Module.Core.Value");

FGameplayTag GetStatTag(EASModuleStat Stat)
{
	switch (Stat)
	{
	case EASModuleStat::AttackPower: return AttackPowerTag;
	case EASModuleStat::MaxHealth: return MaxHealthTag;
	case EASModuleStat::MaxMana: return MaxManaTag;
	case EASModuleStat::MaxStamina: return MaxStaminaTag;
	case EASModuleStat::MoveSpeed: return MoveSpeedTag;
	case EASModuleStat::DamageReduction: return DamageReductionTag;
	case EASModuleStat::BasicSkillCooldownReduction: return BasicSkillCooldownReductionTag;
	case EASModuleStat::ReviveTimeReduction: return ReviveTimeReductionTag;
	default: return FGameplayTag();
	}
}
}

UASModuleStatEffect::UASModuleStatEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	const auto AddStat = [this](const FGameplayAttribute& Attribute, EASModuleStat Stat)
	{
		FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat Magnitude;
		Magnitude.DataTag = GetStatTag(Stat);
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
	};
	AddStat(UASCombatAttributeSet::GetAttackPowerAttribute(), EASModuleStat::AttackPower);
	AddStat(UASHealthAttributeSet::GetMaxHealthAttribute(), EASModuleStat::MaxHealth);
	AddStat(UASPlayerAttributeSet::GetMaxManaAttribute(), EASModuleStat::MaxMana);
	AddStat(UASPlayerAttributeSet::GetMaxStaminaAttribute(), EASModuleStat::MaxStamina);
	AddStat(UASCombatAttributeSet::GetMoveSpeedAttribute(), EASModuleStat::MoveSpeed);
	AddStat(UASHealthAttributeSet::GetDamageReductionAttribute(), EASModuleStat::DamageReduction);
	AddStat(UASPlayerAttributeSet::GetBasicSkillCooldownReductionAttribute(), EASModuleStat::BasicSkillCooldownReduction);
	AddStat(UASPlayerAttributeSet::GetReviveTimeReductionAttribute(), EASModuleStat::ReviveTimeReduction);
}

void UASModuleStatEffect::SetMagnitude(FGameplayEffectSpec& Spec, EASModuleStat Stat, float Value)
{
	for (const FGameplayModifierInfo& Modifier : GetDefault<UASModuleStatEffect>()->Modifiers)
	{
		Spec.SetSetByCallerMagnitude(Modifier.ModifierMagnitude.GetSetByCallerFloat().DataTag, 0.0f);
	}
	Spec.SetSetByCallerMagnitude(GetStatTag(Stat), Value);
}

FGameplayTag UASModuleStatEffect::GetCoreMagnitudeTag()
{
	return CoreValueTag;
}

FGameplayAttribute UASModuleStatEffect::GetStatAttribute(EASModuleStat Stat)
{
	for (const FGameplayModifierInfo& Modifier : GetDefault<UASModuleStatEffect>()->Modifiers)
		if (Modifier.ModifierMagnitude.GetSetByCallerFloat().DataTag == GetStatTag(Stat)) return Modifier.Attribute;
	return FGameplayAttribute();
}

UASModulePercentStatEffect::UASModulePercentStatEffect()
{
	for (FGameplayModifierInfo& Modifier : Modifiers) Modifier.ModifierOp = EGameplayModOp::MultiplyAdditive;
}

void UASModulePercentStatEffect::SetPercent(FGameplayEffectSpec& Spec, EASModuleStat Stat, float Ratio)
{
	for (const FGameplayModifierInfo& Modifier : GetDefault<UASModuleStatEffect>()->Modifiers)
		Spec.SetSetByCallerMagnitude(Modifier.ModifierMagnitude.GetSetByCallerFloat().DataTag, 1.0f);
	Spec.SetSetByCallerMagnitude(GetStatTag(Stat), 1.0f + Ratio);
}

float UASModulePercentStatEffect::GetAttackBonusRatio(const UAbilitySystemComponent* ASC)
{
	if (!ASC) return 0.0f;
	float Bonus = 0.0f;
	for (FActiveGameplayEffectHandle Handle : ASC->GetActiveEffects(FGameplayEffectQuery()))
	{
		const FActiveGameplayEffect* Effect = ASC->GetActiveGameplayEffect(Handle);
		if (Effect && Effect->Spec.Def && Effect->Spec.Def->IsA<UASModulePercentStatEffect>())
			Bonus += Effect->Spec.GetSetByCallerMagnitude(GetStatTag(EASModuleStat::AttackPower), false, 1.0f) - 1.0f;
	}
	return FMath::Max(-0.9f, Bonus);
}
