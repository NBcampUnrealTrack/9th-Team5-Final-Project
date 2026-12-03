#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "ASRadiationAttributeSet.generated.h"

/**
 * 방사능 수치는 0~999이며, 100부터 피폭되고 150에서 게이지가 가득 찬다.
 * 방사능 구역 효과 GE가 수치를 올리고, 서버의 구역 효과 컴포넌트가 내리며 피해를 건다.
 * 서버의 구역 효과 컴포넌트가 플레이어 ASC에 붙이고, HUD 게이지가 읽도록 복제한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRadiationAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	static constexpr float MaxRadiation = 999.0f;
	static constexpr float ExposureRadiation = 100.0f;
	static constexpr float GaugeRadiation = 150.0f;

	UASRadiationAttributeSet();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Radiation, Category = "Attributes|Radiation")
	FGameplayAttributeData Radiation;
	ATTRIBUTE_ACCESSORS_BASIC(UASRadiationAttributeSet, Radiation)

protected:
	UFUNCTION()
	void OnRep_Radiation(const FGameplayAttributeData& OldValue);
};
