#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASRadiationGaugeWidget.generated.h"

class UASRadiationGaugeViewModel;
class UImage;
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
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UProgressBar> Gauge;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ValueText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Label;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> SafeBackground;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ExposureBackground;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor NormalFillColor = FLinearColor(0.5f, 0.85f, 0.12f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor HighFillColor = FLinearColor(0.5f, 0.85f, 0.12f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor WarningFillColor = FLinearColor(0.5f, 0.85f, 0.12f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FLinearColor DamagingFillColor = FLinearColor(0.95f, 0.25f, 0.2f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText LabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText HighLabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText WarningLabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	FText DamagingLabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	float DamagingPulseMinAlpha = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Style")
	float DamagingPulseHz = 1.2f;

private:
	void RenderValue();
	void RenderExposureDivider();
	void RenderStyle();
	void RenderVisibility();

	UPROPERTY(Transient)
	TObjectPtr<UASRadiationGaugeViewModel> ViewModel;
};
