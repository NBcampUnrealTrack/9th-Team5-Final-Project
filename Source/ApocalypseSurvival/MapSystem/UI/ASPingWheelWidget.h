#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "ASPingWheelWidget.generated.h"

/** Alt 드래그 시작점을 중심으로 네 방향의 핑 종류를 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingWheelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowAt(const FVector2D& InScreenPosition, EASPingType InSelectedType);

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	FVector2D ScreenPosition = FVector2D::ZeroVector;
	EASPingType SelectedType = EASPingType::Default;
};
