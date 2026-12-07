#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "ASInventoryBarWidget.generated.h"

class UASInventoryComponent;
class UASInventorySlotWidget;
class UUniformGridPanel;
class UBorder;
class UTextBlock;
class UImage;
class UASInventoryViewModel;

/** Ten quick slots and a separate weapon position, displayed at the bottom right. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASInventoryBarWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASInventoryBarWidget(const FObjectInitializer& ObjectInitializer);
	void SetInventory(UASInventoryComponent* InInventory);
	UFUNCTION(BlueprintPure, Category="Inventory|ViewModel")
	UASInventoryViewModel* GetViewModel() const { return ViewModel; }
	UASInventoryComponent* GetInventory() const { return Inventory; }
	/** Tests the inventory panel, including gaps, rather than the full-screen widget root. */
	bool IsCursorOverInventory() const;
	void ActivateSlot(int32 SlotIndex, FGuid ExpectedItem);
	void DropOneFromSlot(int32 SlotIndex, FGuid ExpectedItem);
	void SwapSlots(int32 FromSlot, int32 ToSlot, FGuid ExpectedFrom, FGuid ExpectedTo);
	void BeginItemDrag();
	void EndItemDrag();

	UFUNCTION(BlueprintCallable, Category = "Inventory")
	virtual void RefreshSlots();

protected:
	virtual void BuildSlotWidgets();
	UASInventorySlotWidget* CreateSlotWidget(int32 Index);
	virtual void NativePreConstruct() override;
	virtual UWidget* GetInventoryBounds() const;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool NativeOnDrop(const FGeometry& Geometry, const FDragDropEvent& Event, UDragDropOperation* Operation) override;

	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UUniformGridPanel> SlotsPanel;

	/** Full-screen transparent area, enabled only during item dragging. */
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UBorder> OutsideDropArea;

	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UBorder> AmmoPanel;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UWidget> AmmoArea;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UBorder> AmmoHintPanel;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> AmmoCountText;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UTextBlock> AmmoStatusText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> AmmoNameText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> AmmoChangeHintText;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UImage> AmmoIcon;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UBorder> AmmoBulletOne;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UBorder> AmmoBulletTwo;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true"))
	TObjectPtr<UBorder> AmmoBulletThree;

	UPROPERTY(EditDefaultsOnly, Category="Inventory|Ammo|Appearance")
	FLinearColor AmmoNormalColor = ASMenuStyle::Text;
	UPROPERTY(EditDefaultsOnly, Category="Inventory|Ammo|Appearance")
	FLinearColor AmmoLowColor = ASMenuStyle::Accent;
	UPROPERTY(EditDefaultsOnly, Category="Inventory|Ammo|Appearance")
	FLinearColor AmmoEmptyColor = ASMenuStyle::Danger;

	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	TSubclassOf<UASInventorySlotWidget> SlotWidgetClass;

	/** Legacy serialized field; runtime fallback is configured in Frontend settings. */
	UPROPERTY(meta=(DeprecatedProperty))
	TSoftClassPtr<UASInventorySlotWidget> DefaultSlotWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category="Inventory|Layout", meta=(ClampMin="1", ClampMax="10"))
	int32 QuickSlotsPerRow = 5;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UASInventorySlotWidget>> Slots;

private:
	void BindViewModel();
	UPROPERTY(Transient)
	TObjectPtr<UASInventoryViewModel> ViewModel;
	UPROPERTY(Transient)
	TObjectPtr<UASInventoryComponent> Inventory;
};
