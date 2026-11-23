#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASOffscreenIndicatorWidget.generated.h"

class UASOffscreenIndicatorEntryWidget;
class UASOffscreenIndicatorViewModel;
class UCanvasPanel;

UCLASS(Blueprintable, meta = (DisplayName = "AS Offscreen Indicator"))
class APOCALYPSESURVIVAL_API UASOffscreenIndicatorWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Offscreen Indicator", meta = (ClampMin = "0.0"))
	float Margin = 40.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Offscreen Indicator")
	TArray<FLinearColor> AllyColors = { FLinearColor(0.25f, 0.75f, 1.0f), FLinearColor(1.0f, 0.65f, 0.2f),
		FLinearColor(0.75f, 0.45f, 1.0f), FLinearColor(0.35f, 1.0f, 0.55f) };
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Offscreen Indicator")
	FLinearColor LocalColor = FLinearColor(1.0f, 0.9f, 0.25f);
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Offscreen Indicator")
	TSubclassOf<UASOffscreenIndicatorEntryWidget> EntryWidgetClass;

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> IndicatorCanvas;
	UPROPERTY(Transient)
	TObjectPtr<UASOffscreenIndicatorViewModel> ViewModel;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UASOffscreenIndicatorEntryWidget>> EntryPool;
};
