#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "ASMapSidePanelWidget.generated.h"

class UASMapEventLegendRowWidget;
class UASMapViewModel;
class UASMapZoneEventRowWidget;
class UBorder;
class UImage;
class USizeBox;
class UTextBlock;
class UTexture2D;
class UUniformGridPanel;
class UVerticalBox;
class UWidget;
struct FStreamableHandle;

/** 확장 맵 왼쪽 상단에 단축키와 범례를, 하단에 밤 웨이브와 지도 현황 및 현재 구역 이벤트를 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMapSidePanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASMapSidePanelWidget(const FObjectInitializer& ObjectInitializer);

	bool HasViewModel() const { return ViewModel != nullptr; }
	void SetViewModel(UASMapViewModel* InViewModel);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	UWidget* Panel = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> StatusPanel;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<USizeBox> PanelWidthBox;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<USizeBox> StatusWidthBox;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> Body;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> StatusBody;

	UPROPERTY(meta = (BindWidget))
	UWidget* NightWaveBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* CountText = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* ToggleMapKeyText = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ToggleMapKeyIcon;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UBorder> ToggleMapKeyChip;

	UPROPERTY(EditDefaultsOnly, Category = "Map Side Panel|Style")
	TMap<FKey, TSoftObjectPtr<UTexture2D>> KeyIcons;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* ReviveText = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* CampText = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* ChestText = nullptr;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ZoneEventSection;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ZoneEventTitleText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UVerticalBox> ZoneEventList;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ZoneEventEmptyText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Map Side Panel")
	TSubclassOf<UASMapZoneEventRowWidget> ZoneEventRowClass;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UWidget> EventLegendSection;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UUniformGridPanel> EventLegendList;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Map Side Panel")
	TSubclassOf<UASMapEventLegendRowWidget> EventLegendRowClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel")
	FText CountFormat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel")
	FText ReviveFormat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel")
	FText CampFormat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel")
	FText ChestFormat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel")
	float MapGap = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map Side Panel", meta = (ClampMin = "0.0"))
	float MinPanelContentWidth = 0.0f;

private:
	void RenderVisibility();
	void RenderCounts();
	void RenderMapStatus();
	void RenderToggleMapKey();
	void RenderZoneEventTitle();
	void RenderZoneEvents();
	void RenderEventLegend();
	void RenderPanelPosition(double CanvasHeight);
	void RenderPanelWidth();

	TSharedPtr<FStreamableHandle> LegendPatternLoad;

	UPROPERTY(Transient)
	TObjectPtr<UASMapViewModel> ViewModel;
};
