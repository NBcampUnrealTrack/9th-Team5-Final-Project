#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASMapSidePanelWidget.generated.h"

class UASMapViewModel;
class UTextBlock;
class UWidget;

/** 확장 맵 왼쪽 패널에 밤 웨이브 적 수, 팀 부활과 캠프·상자 현황, 단축키를 표시한다. */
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
	void RenderPanelPosition();

	UPROPERTY(Transient)
	TObjectPtr<UASMapViewModel> ViewModel;
};
