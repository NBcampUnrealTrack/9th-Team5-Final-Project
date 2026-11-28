#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASRadiationGaugeWidget.generated.h"

class UASRadiationGaugeViewModel;
class UProgressBar;
class UTextBlock;

/** 미니맵 아래에 로컬 플레이어의 방사능과 피폭 상태를 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASRadiationGaugeWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASRadiationGaugeWidget(const FObjectInitializer& ObjectInitializer);

	void TryBindViewModel();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Gauge;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Label;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor NormalFillColor = FLinearColor(0.75f, 0.9f, 0.2f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor DamagingFillColor = FLinearColor(0.95f, 0.25f, 0.2f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText LabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText DamagingLabelText;

private:
	void RenderValue();
	void RenderStyle();
	void RenderVisibility();

	UPROPERTY(Transient)
	TObjectPtr<UASRadiationGaugeViewModel> ViewModel;
};
