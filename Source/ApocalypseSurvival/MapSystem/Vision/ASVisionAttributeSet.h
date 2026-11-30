#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "ASVisionAttributeSet.generated.h"

/**
 * 시야 반경 배율. 구역 효과 GE가 바꾸고 UASVisionSourceComponent::GetVisionRadius가 곱한다.
 * 서버의 구역 효과 컴포넌트가 시야 소스를 가진 폰의 ASC에 붙이며, 서버 판정과 클라이언트 안개가 같은 값을 쓰도록 복제한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASVisionAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	static constexpr float MinVisionRadiusMultiplier = 0.1f;
	static constexpr float MaxVisionRadiusMultiplier = 1.5f;

	UASVisionAttributeSet();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;

	/** 1이면 기본 반경. 구역 효과는 MultiplyAdditive로 곱한다. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_VisionRadiusMultiplier, Category = "Attributes|Vision")
	FGameplayAttributeData VisionRadiusMultiplier;
	ATTRIBUTE_ACCESSORS_BASIC(UASVisionAttributeSet, VisionRadiusMultiplier)

protected:
	UFUNCTION()
	void OnRep_VisionRadiusMultiplier(const FGameplayAttributeData& OldValue);
};
