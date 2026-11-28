#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASPingWheelWidget.generated.h"

class UASPingWheelOptionWidget;
class UASPingWheelViewModel;
class UImage;
class UTextBlock;

/** Alt 드래그 시작점을 중심으로 네 방향의 핑 종류를 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingWheelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASPingWheelViewModel* InViewModel);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UWidget> WheelRoot;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UASPingWheelOptionWidget> DangerOption;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UASPingWheelOptionWidget> OnMyWayOption;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UASPingWheelOptionWidget> HelpOption;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UASPingWheelOptionWidget> EnemyOption;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> DangerHighlight;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> OnMyWayHighlight;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HelpHighlight;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> EnemyHighlight;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CancelMark;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> JammedLabel;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	float HighlightOpacity = 0.55f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JammedOptionOpacity = 0.35f;

private:
	void RenderVisibility();
	void RenderSelection();
	void RenderJammedLabel();
	void UpdateWheelPosition(const FGeometry& Geometry);

	UPROPERTY(Transient)
	TObjectPtr<UASPingWheelViewModel> ViewModel;
};
