#pragma once

#include "CoreMinimal.h"
#include "Components/SlateWrapperTypes.h"
#include "MVVMViewModelBase.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "ASPingWheelViewModel.generated.h"

/** 핑 휠의 표시 상태와 드래그 시작점을 보관한다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASPingWheelViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	bool IsWheelVisible() const { return bWheelVisible; }
	EASPingType GetSelectedType() const { return SelectedType; }
	const FVector2D& GetPressScreenPosition() const { return PressScreenPosition; }
	const FVector2D& GetWheelCenterScreenPosition() const { return WheelCenterScreenPosition; }
	void SetWheelCenterScreenPosition(FVector2D InWheelCenterScreenPosition) { WheelCenterScreenPosition = InWheelCenterScreenPosition; }

	void ShowAt(FVector2D InPressScreenPosition, EASPingType InSelectedType);
	void Hide();

	bool IsJammed() const { return bJammed; }
	void SetJammed(bool bInJammed);

	UFUNCTION(BlueprintPure, FieldNotify, Category = "Ping")
	ESlateVisibility GetJammedLabelVisibility() const;

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsWheelVisible", Category = "Ping", meta = (AllowPrivateAccess = "true"))
	bool bWheelVisible = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsJammed", Category = "Ping", meta = (AllowPrivateAccess = "true"))
	bool bJammed = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "Ping", meta = (AllowPrivateAccess = "true"))
	EASPingType SelectedType = EASPingType::Default;

	/** 데스크톱 절대 좌표계의 드래그 시작점. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "Ping", meta = (AllowPrivateAccess = "true"))
	FVector2D PressScreenPosition = FVector2D::ZeroVector;

	/** 데스크톱 절대 좌표계에서 실제로 배치된 휠의 중심점. */
	FVector2D WheelCenterScreenPosition = FVector2D::ZeroVector;
};
