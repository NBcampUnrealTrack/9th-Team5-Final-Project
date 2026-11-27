#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASBossHealthBarWidget.generated.h"

class UASBossHealthBarViewModel;
class UASStatusEffectIconListWidget;
class UASStatusEffectListViewModel;
class UProgressBar;
class UTextBlock;

UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossHealthBarWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetViewModel(UASBossHealthBarViewModel* InViewModel);
	void SetStatusEffectViewModel(UASStatusEffectListViewModel* InViewModel);
	void SetIntroInputCapture(bool bCapture);

protected:
	virtual void NativeConstruct() override;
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

	UPROPERTY(BlueprintReadOnly, meta = (BindWidgetOptional))
	TObjectPtr<UASStatusEffectIconListWidget> StatusEffectIcons;

	UPROPERTY(EditDefaultsOnly, Category = "Boss Health Bar|Damage Trail", meta = (ClampMin = "0.0", Units = "s"))
	float DamageTrailHoldSeconds = 0.18f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss Health Bar|Damage Trail", meta = (ClampMin = "0.0", Units = "s"))
	float DamageTrailCatchUpSeconds = 0.30f;

private:
	void RefreshView();

	UPROPERTY(Transient)
	TObjectPtr<UASBossHealthBarViewModel> ViewModel;

	bool bCaptureIntroInput = false;
};
