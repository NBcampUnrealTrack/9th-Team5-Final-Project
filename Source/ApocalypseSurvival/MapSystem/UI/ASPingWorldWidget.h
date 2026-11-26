#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Styling/SlateBrush.h"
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

	/** 핑 종류별 아이콘. 흰 실루엣을 핑 색으로 틴트한다. 비우면 화면 안에서는 링을, 화면 밖에서는 거리만 적힌 표시판을 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping")
	TMap<EASPingType, FSlateBrush> PingIcons;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	mutable int32 DrawnPingCount = 0;
};
