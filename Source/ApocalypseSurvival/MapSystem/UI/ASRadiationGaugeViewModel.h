#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "MVVMViewModelBase.h"
#include "ASRadiationGaugeViewModel.generated.h"

/** 전역 뷰모델 컬렉션에 "RadiationGauge"로 등록되는 로컬 방사능 상태. */
UCLASS(BlueprintType, DisplayName = "AS Radiation Gauge Viewmodel")
class APOCALYPSESURVIVAL_API UASRadiationGaugeViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	static const FName GlobalName;

	float GetRadiation() const { return Radiation; }
	bool IsDamaging() const { return bDamaging; }
	void SetRadiation(float Value, bool bInDamaging);

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	float GetRadiationPercent() const;

	UFUNCTION(BlueprintPure, FieldNotify, Category = "AS|Map")
	ESlateVisibility GetGaugeVisibility() const;

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	float Radiation = 0.0f;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsDamaging", Category = "AS|Map", meta = (AllowPrivateAccess = "true"))
	bool bDamaging = false;
};
