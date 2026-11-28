#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMapHudWidget.generated.h"

class UASMapSidePanelWidget;
class UASRadiationGaugeWidget;
class UASZoneEffectHudWidget;
class UVerticalBox;

/**
 * 팀 HUD(WBP_GameHUD)에 배치하는 미니맵·구역 효과 HUD 묶음. 구역이 없는 레벨에서는 접힌다.
 * 확장 맵과 왼쪽 패널은 별도 뷰포트 레이어로 띄운다.
 */
UCLASS(Blueprintable, meta = (DisplayName = "AS Map HUD"))
class APOCALYPSESURVIVAL_API UASMapHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	TSoftClassPtr<UUserWidget> MinimapWidgetClass;

	/** 미니맵의 가로·세로 크기(정사각형). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map", meta = (ClampMin = "64.0"))
	float MinimapSize = 360.0f;

	/** 미니맵 아래에 현재 적용 중인 구역 효과를 보여 준다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	bool bShowZoneEffects = true;

	/** 별도 뷰포트 레이어에 띄우는 확장 맵. 팀 HUD 인스턴스에서 지정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map")
	TSoftClassPtr<UUserWidget> ExpandedMapWidgetClass;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;

private:
	void CreateMapDefinitionWidgets();

	UPROPERTY(Transient)
	TObjectPtr<UVerticalBox> RootBox;

	UPROPERTY(Transient)
	TObjectPtr<UASZoneEffectHudWidget> ZoneEffectHud;

	UPROPERTY(Transient)
	TObjectPtr<UASRadiationGaugeWidget> RadiationGauge;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> ExpandedMapWidget;

	UPROPERTY(Transient)
	TObjectPtr<UASMapSidePanelWidget> MapSidePanelWidget;

	bool bMapDefinitionWidgetsCreated = false;
	bool bMapSidePanelWidgetClassLoadFailed = false;
};
