#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMapSidePanelWidget.generated.h"

class UASMapEventLegendRowWidget;
class UASMapViewModel;
class UASMapZoneEventRowWidget;
class UTextBlock;
class UVerticalBox;
class UWidget;

/** 확장 맵 왼쪽 패널에 밤 웨이브 적 수, 팀 부활과 캠프·상자 현황, 단축키, 구역 이벤트를 표시한다. */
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

	UPROPERTY(meta = (BindWidget))
	UWidget* Panel = nullptr;

	UPROPERTY(meta = (BindWidget))
	UWidget* NightWaveBox = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* CountText = nullptr;

	UPROPERTY(meta = (BindWidget))
	UTextBlock* ToggleMapKeyText = nullptr;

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
	TObjectPtr<UVerticalBox> EventLegendList;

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

private:
	void RenderVisibility();
	void RenderCounts();
	void RenderMapStatus();
	void RenderToggleMapKey();
	void RenderZoneEventTitle();
	void RenderZoneEvents();
	void RenderEventLegend();
	void RenderPanelPosition();

	UPROPERTY(Transient)
	TObjectPtr<UASMapViewModel> ViewModel;
};
