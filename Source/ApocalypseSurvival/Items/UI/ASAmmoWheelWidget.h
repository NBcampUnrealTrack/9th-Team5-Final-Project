#pragma once

#include "Blueprint/UserWidget.h"
#include "ASAmmoWheelWidget.generated.h"

class UASAmmoWheelViewModel;
class UASInventoryComponent;
class UASItemInteractionComponent;
class UImage;
class USizeBox;
class UTextBlock;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASAmmoWheelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static constexpr int32 AuthoredSectorCount = 5;
	void SetInventory(UASInventoryComponent* Inventory, UASItemInteractionComponent* Interaction);
	void PlaceAtCursor(FVector2D ScreenPosition);
	void SelectAt(FVector2D ScreenPosition);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	void Render();
	FVector2D GetWheelPosition(FVector2D ScreenPosition) const;
	TOptional<FVector2D> OpeningCursor;
	float InitialPointerMovement = 0.f;
	UPROPERTY(EditDefaultsOnly, Category = "Appearance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float UnavailableIconOpacity = 0.32f;
	UPROPERTY(EditDefaultsOnly, Category = "Appearance", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float UnavailableCountOpacity = 0.48f;

	UPROPERTY(meta=(BindWidget)) TObjectPtr<USizeBox> WheelArea;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> AmmoNameText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> AmmoStatusText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Segment0;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Segment1;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Segment2;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Segment3;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Segment4;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Icon0;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Icon1;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Icon2;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Icon3;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UImage> Icon4;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Count0;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Count1;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Count2;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Count3;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UTextBlock> Count4;
	UPROPERTY(EditDefaultsOnly, Category="Ammo|Appearance") FLinearColor NormalColor = FLinearColor(.056f, .088f, .12f, .95f);
	UPROPERTY(EditDefaultsOnly, Category="Ammo|Appearance") FLinearColor HoverColor = FLinearColor(.34f, .22f, .07f, .99f);
	UPROPERTY(EditDefaultsOnly, Category="Ammo|Appearance") FLinearColor SelectedColor = FLinearColor(.13f, .28f, .32f, .98f);
	UPROPERTY(EditDefaultsOnly, Category="Ammo|Appearance") FLinearColor UnavailableColor = FLinearColor(.032f, .041f, .053f, .91f);
	UPROPERTY(Transient) TObjectPtr<UASAmmoWheelViewModel> ViewModel;
};
