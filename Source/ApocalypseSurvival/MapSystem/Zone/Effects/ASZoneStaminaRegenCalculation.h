#pragma once

#include "CoreMinimal.h"
#include "GameplayModMagnitudeCalculation.h"
#include "ASZoneStaminaRegenCalculation.generated.h"

/**
 * 구역 효과의 스태미나 회복 감소량을 계산한다.
 * 회복 효과가 작동 중일 때만 회복량을 줄인다.
 * 스태미나가 가득 차 있으면 바가 깜빡이지 않도록 0을 반환한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneStaminaRegenCalculation : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()

public:
	UASZoneStaminaRegenCalculation();

	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;

private:
	FGameplayEffectAttributeCaptureDefinition StaminaDef;
	FGameplayEffectAttributeCaptureDefinition MaxStaminaDef;
};
