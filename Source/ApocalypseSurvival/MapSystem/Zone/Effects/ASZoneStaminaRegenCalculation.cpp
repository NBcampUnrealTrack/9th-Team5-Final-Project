#include "MapSystem/Zone/Effects/ASZoneStaminaRegenCalculation.h"

#include "AbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "GameplayEffect.h"

UASZoneStaminaRegenCalculation::UASZoneStaminaRegenCalculation()
{
	// 실행마다 대상의 현재 스태미나를 읽는다.
	StaminaDef = FGameplayEffectAttributeCaptureDefinition(UASPlayerAttributeSet::GetStaminaAttribute(),
		EGameplayEffectAttributeCaptureSource::Target, false);
	MaxStaminaDef = FGameplayEffectAttributeCaptureDefinition(UASPlayerAttributeSet::GetMaxStaminaAttribute(),
		EGameplayEffectAttributeCaptureSource::Target, false);
	RelevantAttributesToCapture.Add(StaminaDef);
	RelevantAttributesToCapture.Add(MaxStaminaDef);
}

float UASZoneStaminaRegenCalculation::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	static const FGameplayTag ReductionTag = FGameplayTag::RequestGameplayTag(TEXT("Data.Zone.StaminaRegenReduction"));
	// SetByCaller 값에는 구역 효과의 주기가 이미 곱해져 있다.
	const float ReductionPerExecution = Spec.GetSetByCallerMagnitude(ReductionTag, false, 0.0f);
	const UAbilitySystemComponent* ASC = Spec.GetEffectContext().GetInstigatorAbilitySystemComponent();
	if (ReductionPerExecution <= 0.0f || !ASC)
	{
		return 0.0f;
	}

	const FAggregatorEvaluateParameters Parameters;
	float Stamina = 0.0f;
	float MaxStamina = 0.0f;
	if (!GetCapturedAttributeMagnitude(StaminaDef, Spec, Parameters, Stamina)
		|| !GetCapturedAttributeMagnitude(MaxStaminaDef, Spec, Parameters, MaxStamina)
		|| Stamina <= 0.0f || Stamina >= MaxStamina)
	{
		return 0.0f;
	}

	FGameplayTagContainer RegenTags;
	RegenTags.AddTag(ASGameplayTags::Effect_StaminaRegen_Slow);
	RegenTags.AddTag(ASGameplayTags::Effect_StaminaRegen_Fast);
	const FGameplayEffectQuery Query = FGameplayEffectQuery::MakeQuery_MatchAnyEffectTags(RegenTags);
	const FGameplayAttribute StaminaAttribute = UASPlayerAttributeSet::GetStaminaAttribute();
	float RegenRate = 0.0f;
	for (const FActiveGameplayEffectHandle& Handle : ASC->GetActiveEffects(Query))
	{
		const FActiveGameplayEffect* ActiveEffect = ASC->GetActiveGameplayEffect(Handle);
		if (!ActiveEffect || ActiveEffect->bIsInhibited)
		{
			continue;
		}

		const FGameplayEffectSpec& RegenSpec = ActiveEffect->Spec;
		const float Period = RegenSpec.GetPeriod();
		if (Period <= 0.0f)
		{
			continue;
		}

		for (int32 Index = 0; Index < RegenSpec.Modifiers.Num(); ++Index)
		{
			const float Magnitude = RegenSpec.Modifiers[Index].GetEvaluatedMagnitude();
			if (Magnitude > 0.0f && RegenSpec.Def->Modifiers[Index].Attribute == StaminaAttribute)
			{
				RegenRate += Magnitude / Period;
			}
		}
	}

	if (RegenRate <= 0.0f)
	{
		return 0.0f;
	}
	return -FMath::Min(RegenRate * ReductionPerExecution, Stamina);
}
