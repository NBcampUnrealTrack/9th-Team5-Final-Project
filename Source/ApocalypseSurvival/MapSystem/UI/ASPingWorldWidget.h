#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASPingWorldWidget.generated.h"

/** 로컬 플레이어 화면에 월드 핑과 화면 밖 방향을 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingWorldWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASPingWorldWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category = "Map|Test")
	int32 GetDrawnPingCountForTest() const { return DrawnPingCount; }

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	mutable int32 DrawnPingCount = 0;
};
