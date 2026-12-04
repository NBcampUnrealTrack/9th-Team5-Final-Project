#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ASItemInteractionComponent.generated.h"

class AASLootChest;
class AASDroppedItem;
class AASPlayerController;
class UASInventoryComponent;
class UASLootWidget;
class UASInventoryBarWidget;
class UInputComponent;
class UASInventoryPanelWidget;
class UASInventoryViewModel;
class UASAmmoWheelWidget;
class UASItemDefinition;
enum class EASPlayerMenuTab : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASInventoryActionFailedSignature, FText, Message);

/** Controller-owned RPC bridge. Finds an existing player inventory; never creates one. */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASItemInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASItemInteractionComponent();
	bool TryInteractWith(AActor* Target);
	bool RequestPickupDroppedItem(AASDroppedItem* Item);
	void HandleWorldRightClick();
	void ActivateSlotFromKey(int32 SlotIndex);
	void CancelPendingInteraction();
	bool HasPendingInteraction() const { return PendingTarget.IsValid(); }
	bool IsLootOpen() const;
	bool IsOverLootPanel(const FVector2D& ScreenPosition) const;
	bool IsCursorOverInventory() const;

	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void ToggleInventory();
	/** Open a requested shared-menu page without toggling an already-open inventory closed. */
	void OpenInventoryMenuTab(EASPlayerMenuTab Tab);
	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void CloseInventory();
	/** 다른 창으로 전환할 때 사용. 닫는 효과음 없이 닫는다. */
	void CloseInventoryQuietly();
	UFUNCTION(BlueprintPure, Category = "Item|Inventory")
	bool IsInventoryOpen() const;
	bool IsQuestJournalOpen() const;
	UPROPERTY(BlueprintAssignable, Category = "Item|Inventory")
	FASInventoryActionFailedSignature OnInventoryActionFailed;
	/** Only the nameplate can select a dropped item as a local hover target. */
	void SetHoveredDroppedItemLabel(AASDroppedItem* Item, bool bHovered);

	/** Toggles persistent nameplate visibility independently of the held reveal key. */
	UFUNCTION(BlueprintCallable, Category = "Item|Drop")
	void ToggleDroppedItemNames();

	UFUNCTION(BlueprintPure, Category = "Item|Drop")
	bool AreDroppedItemNamesVisible() const { return bAlwaysShowDroppedItemNames || bHoldingDroppedItemReveal; }

	bool CanShowDroppedItemName(const AASDroppedItem& Item) const;

	UFUNCTION(BlueprintPure, Category = "Item")
	UASInventoryComponent* GetPlayerInventory() const;

	UFUNCTION(BlueprintPure, Category="Item|ViewModel")
	UASInventoryViewModel* GetInventoryViewModel();
	bool HasSelectableRangedWeapon() const;
	bool RequestSelectAmmo(UASItemDefinition* Definition);
	void RequestCycleAmmo();
	bool OpenAmmoWheel();
	void ConfirmAmmoWheel();
	void CloseAmmoWheel();
	bool IsAmmoWheelOpen() const;

	UFUNCTION(BlueprintCallable, Category = "Item")
	void RequestLoot(AASLootChest* Chest, FGuid InstanceId, int32 Quantity);
	void RequestLootToQuickSlot(AASLootChest* Chest, FGuid InstanceId, int32 Quantity, int32 TargetSlot, FGuid ExpectedTarget);

	/** Drop the current whole loot stack without requiring a free player-inventory slot. */
	UFUNCTION(BlueprintCallable, Category = "Loot")
	void RequestDropLoot(AASLootChest* Chest, FGuid InstanceId);

	UFUNCTION(BlueprintCallable, Category = "Loot|Relic")
	void RequestClaimRelic(AASLootChest* Chest);

	UFUNCTION(BlueprintCallable, Category = "Item")
	void RequestUseItem(FGuid InstanceId);

	UFUNCTION(BlueprintCallable, Category = "Item")
	void RequestEquipItem(FGuid InstanceId);

	UFUNCTION(BlueprintCallable, Category = "Item")
	void RequestUnequipItem();

	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void RequestActivateSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void RequestSwapSlots(int32 FromSlot, int32 ToSlot, FGuid ExpectedFrom, FGuid ExpectedTo);

	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void RequestDropSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(BlueprintCallable, Category = "Item|Inventory")
	void RequestDropOneFromSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(BlueprintCallable, Category = "Loot")
	void CloseLoot();

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void CloseInventoryInternal(bool bPlaySound);
	UPROPERTY(Transient)
	TObjectPtr<UASInventoryViewModel> InventoryViewModel;
	UFUNCTION(Client, Reliable)
	void ClientInventoryActionFailed(const FText& Message);
	AASPlayerController* GetASController() const;
	bool CanReachTarget(AActor* Target) const;
	void InitializeInventoryBar();
	void HandleInventoryWorldRightClick();
	void UpdateDroppedItemHover();
	void RefreshDroppedItemNames();

	UFUNCTION(Server, Reliable)
	void ServerActivateSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(Server, Reliable)
	void ServerSelectAmmo(int32 Index);
	UFUNCTION(Server, Reliable)
	void ServerCycleAmmo();

	UFUNCTION(Server, Reliable)
	void ServerSwapSlots(int32 FromSlot, int32 ToSlot, FGuid ExpectedFrom, FGuid ExpectedTo);

	UFUNCTION(Server, Reliable)
	void ServerDropSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(Server, Reliable)
	void ServerDropOneFromSlot(int32 SlotIndex, FGuid ExpectedItem);

	UFUNCTION(Server, Reliable)
	void ServerInteract(AActor* Target);

	UFUNCTION(Server, Reliable)
	void ServerTakeLoot(AASLootChest* Chest, FGuid InstanceId, int32 Quantity, int32 TargetSlot, FGuid ExpectedTarget);

	UFUNCTION(Server, Reliable)
	void ServerDropLoot(AASLootChest* Chest, FGuid InstanceId);

	UFUNCTION(Server, Reliable)
	void ServerClaimRelic(AASLootChest* Chest);

	UFUNCTION(Server, Reliable)
	void ServerUseItem(FGuid InstanceId);

	UFUNCTION(Server, Reliable)
	void ServerEquipItem(FGuid InstanceId);

	UFUNCTION(Server, Reliable)
	void ServerUnequipItem();

	UFUNCTION(Server, Reliable)
	void ServerCloseLoot();

	UFUNCTION(Client, Reliable)
	void ClientOpenLoot(AASLootChest* Chest);

	UFUNCTION()
	void HandleLootClosed();

	UPROPERTY(EditDefaultsOnly, Category = "Loot")
	TSubclassOf<UASLootWidget> LootWidgetClass;
	UPROPERTY()
	TSoftClassPtr<UASLootWidget> DefaultLootWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UASLootWidget> LootWidget;

	/** Designer-authored quick-slot view; defaults to WBP_InventoryBar. */
	UPROPERTY(EditDefaultsOnly, Category = "Item|Inventory")
	TSubclassOf<UASInventoryBarWidget> InventoryBarClass;
	UPROPERTY()
	TSoftClassPtr<UASInventoryBarWidget> DefaultInventoryBarClass;

	UPROPERTY(Transient)
	TObjectPtr<UASInventoryBarWidget> InventoryBar;

	UPROPERTY(EditDefaultsOnly, Category = "Item|Inventory")
	TSubclassOf<UASInventoryPanelWidget> InventoryPanelClass;
	UPROPERTY()
	TSoftClassPtr<UASInventoryPanelWidget> DefaultInventoryPanelClass;
	UPROPERTY(Transient)
	TObjectPtr<UASInventoryPanelWidget> InventoryPanel;
	UPROPERTY(Transient)
	TObjectPtr<UASAmmoWheelWidget> AmmoWheel;

	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> InventoryInput;

	TWeakObjectPtr<AActor> PendingTarget;
	TWeakObjectPtr<AASDroppedItem> HoveredDroppedItem;
	TWeakObjectPtr<AASDroppedItem> HoveredDroppedItemLabel;
	TWeakObjectPtr<AASLootChest> OpenChest;
	TWeakObjectPtr<AASLootChest> ServerOpenChest;
	TWeakObjectPtr<APawn> ServerLootPawn;
	TWeakObjectPtr<APawn> LootPawn;
	double PendingStartedAt = 0.0;
	bool bAlwaysShowDroppedItemNames = false;
	bool bHoldingDroppedItemReveal = false;
};
