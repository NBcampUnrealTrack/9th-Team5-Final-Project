#pragma once

#include "CoreMinimal.h"
#include "GameplayModMagnitudeCalculation.h"
#include "ASZoneStaminaDrainCalculation.generated.h"

/**
 * 구역 효과의 스태미나 소모량. 행이 SetByCaller(Data.Zone.StaminaDrain)로 넣은 값을 쓰되,
 * 스태미나가 가득 차 있으면 0을 돌려준다.
 *
 * 가득 찬 상태에서 깎으면 다음 회복이 곧바로 최대치로 되돌려 바 끝만 깜빡인다.
 * 주기 효과는 실행할 때마다 크기를 다시 계산하므로, 매 실행 시점의 스태미나로 판단한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneStaminaDrainCalculation : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()

public:
	UASZoneStaminaDrainCalculation();

	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;

private:
	FGameplayEffectAttributeCaptureDefinition StaminaDef;
	FGameplayEffectAttributeCaptureDefinition MaxStaminaDef;
};
