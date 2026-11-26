#include "MapSystem/Zone/Effects/ASZoneStaminaDrainCalculation.h"

#include "GAS/Attributes/ASPlayerAttributeSet.h"

UASZoneStaminaDrainCalculation::UASZoneStaminaDrainCalculation()
{
	// 스냅샷 없이 대상의 현재 값을 읽어야 실행마다 가득 찼는지 판단할 수 있다.
	StaminaDef = FGameplayEffectAttributeCaptureDefinition(UASPlayerAttributeSet::GetStaminaAttribute(),
		EGameplayEffectAttributeCaptureSource::Target, false);
	MaxStaminaDef = FGameplayEffectAttributeCaptureDefinition(UASPlayerAttributeSet::GetMaxStaminaAttribute(),
		EGameplayEffectAttributeCaptureSource::Target, false);
	RelevantAttributesToCapture.Add(StaminaDef);
	RelevantAttributesToCapture.Add(MaxStaminaDef);
}

float UASZoneStaminaDrainCalculation::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	static const FGameplayTag DrainTag = FGameplayTag::RequestGameplayTag(TEXT("Data.Zone.StaminaDrain"));
	const float Drain = Spec.GetSetByCallerMagnitude(DrainTag, false, 0.0f);

	const FAggregatorEvaluateParameters Parameters;
	float Stamina = 0.0f;
	float MaxStamina = 0.0f;
	const bool bFull = GetCapturedAttributeMagnitude(StaminaDef, Spec, Parameters, Stamina)
		&& GetCapturedAttributeMagnitude(MaxStaminaDef, Spec, Parameters, MaxStamina)
		&& Stamina >= MaxStamina;
	return Drain < 0.0f && bFull ? 0.0f : Drain;
}
