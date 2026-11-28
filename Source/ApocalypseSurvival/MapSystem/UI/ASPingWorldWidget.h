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

	/** 화면 안 핑 아이콘의 기본 크기(px). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "1.0", DisplayName = "Icon Size (px)"))
	float IconSize = 45.0f;

	/** 확산 링의 지속 시간. 0이면 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "0.0", Units = "s"))
	float PulseDuration = 1.0f;

	/** 확산 링 반지름의 증가량(px). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "0.0", DisplayName = "Pulse Growth (px)"))
	float PulseGrowth = 28.0f;

	/** 생성 직후 아이콘의 확대 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "1.0"))
	float PopScale = 1.4f;

	/** 아이콘이 기본 크기로 돌아오는 시간. 0이면 끈다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "0.0", Units = "s"))
	float PopDuration = 0.25f;

	/** 지면 점의 지름(px). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "1.0", DisplayName = "Anchor Dot Size (px)"))
	float AnchorDotSize = 8.0f;

	/** 지면 점과 아이콘 중심의 높이 차이(px). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping", meta = (ClampMin = "0.0", DisplayName = "Float Height (px)"))
	float FloatHeight = 50.0f;

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	mutable int32 DrawnPingCount = 0;
};
