#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/Combat/ASDamageNumberTypes.h"
#include "ASDamageNumberWidget.generated.h"

class AASPlayerController;
class UASDamageNumberViewModel;
class UASLocalSettingsSubsystem;
class UCanvasPanel;
class UTextBlock;
class UWidgetAnimation;
struct FASDamageNumberPresentation;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASDamageNumberEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowNumber(const FASDamageNumberPresentation& Number, float Age, float Duration);
	void Recycle();

private:
	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> DamageText;

	UPROPERTY(Transient, meta = (BindWidgetAnim))
	TObjectPtr<UWidgetAnimation> PopupAnimation;

	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers")
	FLinearColor OwnDamageColor = FLinearColor(1.0f, 0.91f, 0.53f);

	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers")
	FLinearColor OtherDamageColor = FLinearColor(0.88f, 0.94f, 1.0f);
};

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASDamageNumberLayerWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers")
	TSubclassOf<UASDamageNumberEntryWidget> EntryWidgetClass;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void ReceiveNumbers(const TArray<FASDamageNumberEntry>& Batch);
	void ReleaseInactiveNumbers();
	void RenderNumbers(const FGeometry& Geometry, double Now);
	void ReleaseEntry(UASDamageNumberEntryWidget& Entry);

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCanvasPanel> DamageNumberCanvas;

	/** Horizontal stagger and vertical distance between numbers on the same monster, in Slate units. */
	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers", meta = (ClampMin = "0.0"))
	FVector2D StackSpacing = FVector2D(4.0, 18.0);

	/** Maximum number of recycled widgets to keep when they are no longer visible. */
	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers", meta = (ClampMin = "0"))
	int32 MaxPooledNumbers = 32;

	UPROPERTY(EditDefaultsOnly, Category = "Damage Numbers", meta = (ClampMin = "0.1", ClampMax = "5.0", Units = "s"))
	float DisplayDuration = 0.8f;

	UPROPERTY(Transient)
	TObjectPtr<UASDamageNumberViewModel> ViewModel;

	UPROPERTY(Transient)
	TMap<int64, TObjectPtr<UASDamageNumberEntryWidget>> ActiveWidgets;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UASDamageNumberEntryWidget>> InactiveWidgets;

	TWeakObjectPtr<AASPlayerController> BoundController;
	TWeakObjectPtr<UASLocalSettingsSubsystem> Settings;
	FDelegateHandle NumbersChangedHandle;
};
