#pragma once

#include "CoreMinimal.h"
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

	void ShowAt(FVector2D InPressScreenPosition, EASPingType InSelectedType);
	void Hide();

private:
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter = "IsWheelVisible", Category = "Ping", meta = (AllowPrivateAccess = "true"))
	bool bWheelVisible = false;

	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "Ping", meta = (AllowPrivateAccess = "true"))
	EASPingType SelectedType = EASPingType::Default;

	/** 데스크톱 절대 좌표계의 드래그 시작점. */
	UPROPERTY(BlueprintReadOnly, FieldNotify, Getter, Category = "Ping", meta = (AllowPrivateAccess = "true"))
	FVector2D PressScreenPosition = FVector2D::ZeroVector;
};
