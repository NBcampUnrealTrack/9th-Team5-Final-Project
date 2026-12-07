#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASBossHealthBarWidget.generated.h"

class UASBossHealthBarViewModel;
class UASStatusEffectIconListWidget;
class UASStatusEffectListViewModel;
class UProgressBar;
class USpacer;
class UTextBlock;
class UWidget;

/**
 * WBP places GuardBand in the HealthFillBar overlay, left aligned with Fill vertical alignment and a (0, 0.5) render pivot.
 * Its authored color and natural width are preserved; this widget only positions and scales it.
 */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossHealthBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASBossHealthBarViewModel* InViewModel);
	void SetStatusEffectViewModel(UASStatusEffectListViewModel* InViewModel);
	void SetIntroInputCapture(bool bCapture);
	/** Returns the left-edge translation that centers the marker on the health fraction. The widget no longer uses it since the marker became a band; kept for its existing test. */
	static float CalculatePhaseMarkerX(float BarWidth, float MarkerWidth, float PhaseMarkerFill);
	static bool CalculateGuardBandTransform(float BarWidth, float NaturalWidth, float Start, float End, float& OutTranslationX, float& OutScaleX);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UTextBlock> BossNameText;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UProgressBar> DamageTrailBar;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget))
	TObjectPtr<UProgressBar> HealthFillBar;

	/**
	 * Covers the bar from 0% to the phase threshold, clipped to the current health fill.
	 * Place it in HealthFillBar's overlay: left aligned, fill vertical alignment, render pivot (0, 0.5),
	 * and the same padding as HealthFillBar. Code sets its offset and horizontal scale.
	 */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PhaseMarker;

	/** Place in the same Overlay as HealthFillBar, left aligned with a (0, 0.5) transform pivot; its color is authored in WBP. */
	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UWidget> GuardBand;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UASStatusEffectIconListWidget> StatusEffectIcons;

	// A collapsed Designer spacer provides the gap below the timeline without consuming layout space.
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<USpacer> DayNightTimelineGap;

	UPROPERTY(EditDefaultsOnly, Category = "Boss Health Bar|Damage Trail", meta = (ClampMin = "0.0", Units = "s"))
	float DamageTrailHoldSeconds = 0.18f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss Health Bar|Damage Trail", meta = (ClampMin = "0.0", Units = "s"))
	float DamageTrailCatchUpSeconds = 0.30f;

private:
	void RefreshView();
	void UpdateTimelinePlacement(const FGeometry& MyGeometry);
	void UpdatePhaseMarker();
	void UpdateGuardBand();

	UPROPERTY(Transient)
	TObjectPtr<UASBossHealthBarViewModel> ViewModel;

	TWeakObjectPtr<UWidget> BossVisualGroup;
	FVector2D AuthoredBarTranslation = FVector2D::ZeroVector;
	bool bCaptureIntroInput = false;
};
