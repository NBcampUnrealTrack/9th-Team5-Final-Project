#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/UI/ASInventoryPanelWidget.h"
#include "Items/UI/ViewModels/ASInventoryViewModel.h"

#include "Blueprint/UserWidget.h"
#include "Core/Framework/ASPlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Interaction/ASInteractable.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/ASItemInstance.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Items/UI/ASLootWidget.h"
#include "Items/UI/ASInventoryBarWidget.h"
#include "Items/UI/ASAmmoWheelWidget.h"
#include "Items/UI/ASInventoryPanelWidget.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/GAS/ASTargetedItemUseAbility.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"
#include "EngineUtils.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "AbilitySystemComponent.h"
#include "Items/GAS/ASItemAbilityLibrary.h"
#include "Skills/ASSkillTags.h"
#include "Relics/ASRelicComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "GAS/ASAbilityTags.h"

namespace
{
	// Slate reserves INDEX_NONE to append the overlay slot above existing slots.
	constexpr int32 LootScreenZOrder = 0;
	constexpr int32 InventoryBarZOrder = 1;

	bool IsDeadPawn(const AASPlayerController* PC)
	{
		const AASPlayerCharacter* Pawn = PC ? Cast<AASPlayerCharacter>(PC->GetPawn()) : nullptr;
		return Pawn && Pawn->IsDead();
	}
	
	bool IsSwappingWeapon(const AASPlayerController* PC)
	{
		const AASPlayerCharacter* Pawn = PC ? Cast<AASPlayerCharacter>(PC->GetPawn()) : nullptr;
		const UAbilitySystemComponent* ASC = Pawn ? Pawn->GetAbilitySystemComponent() : nullptr;
		return ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_WeaponSwapping);
	}
}

UASItemInteractionComponent::UASItemInteractionComponent()
{
	DefaultInventoryBarClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_InventoryBar.WBP_InventoryBar_C"));
	DefaultInventoryPanelClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_InventoryPanel.WBP_InventoryPanel_C"));
	DefaultLootWidgetClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_Loot.WBP_Loot_C"));
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

AASPlayerController* UASItemInteractionComponent::GetASController() const
{
	return Cast<AASPlayerController>(GetOwner());
}

UASInventoryComponent* UASItemInteractionComponent::GetPlayerInventory() const
{
	const AASPlayerController* PC = GetASController();
	if (!PC || !IsValid(PC->GetPawn())) return nullptr;
	if (UASInventoryComponent* Inventory = PC->GetInventoryComponent()) return Inventory;
	if (UASInventoryComponent* Inventory = PC->GetPawn()->FindComponentByClass<UASInventoryComponent>()) return Inventory;
	return PC->PlayerState ? PC->PlayerState->FindComponentByClass<UASInventoryComponent>() : nullptr;
}

bool UASItemInteractionComponent::CanReachTarget(AActor* Target) const
{
	const AASPlayerController* PC = GetASController();
	if (!PC || !IsValid(PC->GetPawn()) || !IsValid(Target)
		|| !Target->Implements<UASInteractable>()) return false;
	const float Range = IASInteractable::Execute_GetInteractionRange(Target);
	return Range >= 0.0f && FVector::DistSquared(PC->GetPawn()->GetActorLocation(),
		IASInteractable::Execute_GetInteractionLocation(Target)) <= FMath::Square(Range);
}

bool UASItemInteractionComponent::TryInteractWith(AActor* Target)
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || !IsValid(PC->GetPawn()) || !IsValid(Target)
		|| !Target->Implements<UASInteractable>() || Target->IsA<AASDroppedItem>()) return false;
	CloseLoot();
	PendingTarget = Target;
	PendingStartedAt = GetWorld()->GetTimeSeconds();
	if (CanReachTarget(Target))
	{
		PC->StopMovement();
		ServerInteract(Target);
		CancelPendingInteraction();
	}
	else PC->RequestMoveTo(IASInteractable::Execute_GetInteractionLocation(Target));
	return true;
}

bool UASItemInteractionComponent::RequestPickupDroppedItem(AASDroppedItem* Item)
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || IsDeadPawn(PC) || IsSwappingWeapon(PC) || !IsValid(PC->GetPawn())
		|| !IsValid(Item) || !Item->GetDroppedItem() || !CanShowDroppedItemName(*Item) || !GetPlayerInventory()) return false;
	CloseLoot();
	PendingTarget = Item;
	PendingStartedAt = GetWorld()->GetTimeSeconds();
	if (CanReachTarget(Item))
	{
		PC->StopMovement();
		ServerInteract(Item);
		CancelPendingInteraction();
	}
	else PC->RequestMoveTo(Item->GetActorLocation());
	return true;
}

bool UASItemInteractionComponent::IsCursorOverInventory() const
{
	return (IsValid(InventoryPanel) && InventoryPanel->IsCursorOverInventory())
		|| (IsValid(InventoryBar) && InventoryBar->IsCursorOverInventory());
}

void UASItemInteractionComponent::HandleWorldRightClick()
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || IsDeadPawn(PC) || !IsValid(PC->GetPawn())
		|| IsInventoryOpen() || IsCursorOverInventory()) return;
	if (UAbilitySystemComponent* ASC = UASItemAbilityLibrary::ResolveInventoryAbilitySystem(GetPlayerInventory(), PC->GetPawn());
		ASC && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Targeting))
	{
		ASC->LocalInputCancel();
	}
	PC->RequestCursorGroundMove();
}

void UASItemInteractionComponent::HandleInventoryWorldRightClick()
{
	const AASPlayerController* PC = GetASController();
	// MoveAction already handles a mapped world click, including its interaction and attack priorities.
	if (PC && !PC->IsMoveInputKeyMapped(EKeys::RightMouseButton))
	{
		HandleWorldRightClick();
	}
}

void UASItemInteractionComponent::CancelPendingInteraction()
{
	PendingTarget.Reset();
}

void UASItemInteractionComponent::SetHoveredDroppedItemLabel(AASDroppedItem* Item, const bool bHovered)
{
	if (bHovered && IsValid(Item) && CanShowDroppedItemName(*Item)) HoveredDroppedItemLabel = Item;
	else if (HoveredDroppedItemLabel.Get() == Item) HoveredDroppedItemLabel.Reset();
}

bool UASItemInteractionComponent::CanShowDroppedItemName(const AASDroppedItem& Item) const
{
	return AreDroppedItemNamesVisible() || Item.IsInInitialNameReveal();
}

void UASItemInteractionComponent::ToggleDroppedItemNames()
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || PC->IsInGameMenuOpen()) return;

	const bool bWasRevealing = AreDroppedItemNamesVisible();
	bAlwaysShowDroppedItemNames = !bAlwaysShowDroppedItemNames;
	if (AreDroppedItemNamesVisible() != bWasRevealing) RefreshDroppedItemNames();
}

void UASItemInteractionComponent::RefreshDroppedItemNames()
{
	for (TActorIterator<AASDroppedItem> It(GetWorld()); It; ++It)
	{
		It->RefreshNameVisibility();
	}
}

void UASItemInteractionComponent::UpdateDroppedItemHover()
{
	AASDroppedItem* Next = nullptr;
	AASPlayerController* PC = GetASController();
	if (PC && IsValid(PC->GetPawn()) && PC->bShowMouseCursor && !IsDeadPawn(PC)
		&& !IsCursorOverInventory() && !IsLootOpen() && !IsInventoryOpen()
		&& FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsDragDropping())
	{
		AASDroppedItem* Label = HoveredDroppedItemLabel.Get();
		if (Label && Label->GetDroppedItem() && CanShowDroppedItemName(*Label)) Next = Label;
	}
	if (HoveredDroppedItem.Get() != Next)
	{
		if (HoveredDroppedItem.IsValid()) HoveredDroppedItem->SetWorldHovered(false);
		HoveredDroppedItem = Next;
		if (Next) Next->SetWorldHovered(true);
	}
}

void UASItemInteractionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController()) return;
	const bool bWasRevealing = AreDroppedItemNamesVisible();
	bHoldingDroppedItemReveal = !PC->IsInGameMenuOpen()
		&& (PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt));
	if (AreDroppedItemNamesVisible() != bWasRevealing) RefreshDroppedItemNames();
	InitializeInventoryBar();
	if (IsInventoryOpen() && (!PC->GetPawn() || IsDeadPawn(PC))) CloseInventory();
	UpdateDroppedItemHover();
	if (InventoryBar && InventoryBar->GetInventory() != GetPlayerInventory())
		InventoryBar->SetInventory(GetPlayerInventory());
	// 사망(관전) 중에는 퀵슬롯 바를 숨긴다. 리스폰으로 새 폰이 살아 있으면 다시 보인다.
	if (InventoryBar)
	{
		const ESlateVisibility BarVisibility = IsDeadPawn(PC)
			? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible;
		if (InventoryBar->GetVisibility() != BarVisibility) InventoryBar->SetVisibility(BarVisibility);
	}
	if (PendingTarget.IsValid())
	{
		if (!IsValid(PC->GetPawn()) || GetWorld()->GetTimeSeconds() - PendingStartedAt > 10.0)
		{
			CancelPendingInteraction();
		}
		else if (CanReachTarget(PendingTarget.Get()))
		{
			PC->StopMovement();
			ServerInteract(PendingTarget.Get());
			CancelPendingInteraction();
		}
	}
	if (IsLootOpen() && (!CanReachTarget(OpenChest.Get()) || LootPawn.Get() != PC->GetPawn())) CloseLoot();
}

void UASItemInteractionComponent::ServerInteract_Implementation(AActor* Target)
{
	AASPlayerController* PC = GetASController();
	if (!CanReachTarget(Target) || !IASInteractable::Execute_CanInteract(Target, PC->GetPawn())) return;
	if (Target->IsA<AASDroppedItem>())
	{
		// 무기 교체 중에는 줍지 않는다. 상자 열기는 막지 않는다.
		if (IsSwappingWeapon(PC)) return;
		// A pickup selected while visible may reach the item after its nameplate hides.
		IASInteractable::Execute_Interact(Target, PC->GetPawn());
		return;
	}
	AASLootChest* Chest = Cast<AASLootChest>(Target);
	if (Chest && !GetPlayerInventory()) return;
	IASInteractable::Execute_Interact(Target, PC->GetPawn());
	if (IsValid(Chest))
	{
		ServerOpenChest = Chest;
		ServerLootPawn = PC->GetPawn();
		ClientOpenLoot(Chest);
	}
}

void UASItemInteractionComponent::RequestLoot(AASLootChest* Chest, const FGuid InstanceId, const int32 Quantity)
{
	if (GetASController() && GetASController()->IsLocalController() && IsValid(Chest)
		&& InstanceId.IsValid() && Quantity > 0) ServerTakeLoot(Chest, InstanceId, Quantity, INDEX_NONE, FGuid());
}

void UASItemInteractionComponent::RequestLootToQuickSlot(AASLootChest* Chest, const FGuid InstanceId, const int32 Quantity,
	const int32 TargetSlot, const FGuid ExpectedTarget)
{
	const AASPlayerController* PC = GetASController();
	if (PC && PC->IsLocalController() && IsLootOpen() && IsValid(Chest) && Chest == OpenChest.Get()
		&& InstanceId.IsValid() && Quantity > 0 && TargetSlot >= 0)
		ServerTakeLoot(Chest, InstanceId, Quantity, TargetSlot, ExpectedTarget);
}

void UASItemInteractionComponent::ServerTakeLoot_Implementation(AASLootChest* Chest, const FGuid InstanceId,
	const int32 Quantity, const int32 TargetSlot, const FGuid ExpectedTarget)
{
	AASPlayerController* PC = GetASController();
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (!PC || !Inventory || Quantity <= 0 || !InstanceId.IsValid() || Chest != ServerOpenChest.Get()
		|| ServerLootPawn.Get() != PC->GetPawn() || !CanReachTarget(Chest)) return;
	Chest->TakeLootToSlot(PC->GetPawn(), Inventory, InstanceId, Quantity, TargetSlot, ExpectedTarget);
}

void UASItemInteractionComponent::RequestDropLoot(AASLootChest* Chest, const FGuid InstanceId)
{
	AASPlayerController* PC = GetASController();
	if (PC && PC->IsLocalController() && IsLootOpen() && IsValid(Chest)
		&& Chest == OpenChest.Get() && InstanceId.IsValid()) ServerDropLoot(Chest, InstanceId);
}

void UASItemInteractionComponent::ServerDropLoot_Implementation(AASLootChest* Chest, const FGuid InstanceId)
{
	AASPlayerController* PC = GetASController();
	if (!PC || !GetPlayerInventory() || !IsValid(Chest) || !InstanceId.IsValid()
		|| Chest != ServerOpenChest.Get() || ServerLootPawn.Get() != PC->GetPawn() || !CanReachTarget(Chest)) return;
	Chest->DropLoot(PC->GetPawn(), InstanceId);
}

void UASItemInteractionComponent::RequestClaimRelic(AASLootChest* Chest)
{
	AASPlayerController* PC = GetASController();
	if (PC && PC->IsLocalController() && IsLootOpen() && IsValid(Chest)
		&& Chest == OpenChest.Get())
	{
		ServerClaimRelic(Chest);
	}
}

void UASItemInteractionComponent::ServerClaimRelic_Implementation(AASLootChest* Chest)
{
	AASPlayerController* PC = GetASController();
	if (!PC || !IsValid(Chest) || Chest != ServerOpenChest.Get()
		|| ServerLootPawn.Get() != PC->GetPawn() || !CanReachTarget(Chest))
	{
		return;
	}

	FString Error;
	if (Chest->ClaimRelicReward(PC->GetPawn(), Error))
	{
		UE_LOG(LogTemp, Log, TEXT("[Relic Reward] Claim succeeded for %s."), *GetNameSafe(PC->GetPawn()));
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[Relic Reward] Claim failed: %s"), *Error);
		// 실패 이유를 본인에게 알린다 (슬롯 가득 참 / 이미 보유 등). 유물은 상자에 남아 다른 플레이어가 가져갈 수 있다.
		FString Message = TEXT("유물을 획득하지 못했습니다.");
		if (Error.Contains(TEXT("no free relic slots"))) Message = TEXT("유물 슬롯이 가득 찼습니다.");
		else if (Error.Contains(TEXT("already equipped"))) Message = TEXT("이미 보유한 유물입니다.");
		PC->ClientMessage(Message);
	}
}

void UASItemInteractionComponent::RequestUseItem(const FGuid InstanceId)
{
	if (GetASController() && GetASController()->IsLocalController() && InstanceId.IsValid()) ServerUseItem(InstanceId);
}

void UASItemInteractionComponent::ServerUseItem_Implementation(const FGuid InstanceId)
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory()) Inventory->UseItem(InstanceId, GetASController()->GetPawn());
}

void UASItemInteractionComponent::RequestEquipItem(const FGuid InstanceId)
{
	if (GetASController() && GetASController()->IsLocalController() && InstanceId.IsValid()) ServerEquipItem(InstanceId);
}

void UASItemInteractionComponent::ServerEquipItem_Implementation(const FGuid InstanceId)
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory()) Inventory->EquipItem(InstanceId, GetASController()->GetPawn());
}

void UASItemInteractionComponent::RequestUnequipItem()
{
	if (GetASController() && GetASController()->IsLocalController()) ServerUnequipItem();
}

void UASItemInteractionComponent::ServerUnequipItem_Implementation()
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory()) Inventory->UnequipItem();
}

void UASItemInteractionComponent::InitializeInventoryBar()
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalPlayerController()) return;
	if (!InventoryInput)
	{
		InventoryInput = NewObject<UInputComponent>(PC, TEXT("InventorySlotInput"));
		InventoryInput->RegisterComponent();
		InventoryInput->Priority = 1;
		FInputKeyBinding RightClick(FInputChord(EKeys::RightMouseButton), IE_Pressed);
		RightClick.bConsumeInput = true;
		RightClick.KeyDelegate.GetDelegateForManualSet().BindUObject(this, &ThisClass::HandleInventoryWorldRightClick);
		InventoryInput->KeyBindings.Add(RightClick);
		PC->PushInputComponent(InventoryInput);
	}
	if (!InventoryBar)
	{
		InventoryBar = CreateWidget<UASInventoryBarWidget>(PC,
			InventoryBarClass ? InventoryBarClass.Get() : DefaultInventoryBarClass.LoadSynchronous());
		if (InventoryBar)
		{
			InventoryBar->SetInventory(GetPlayerInventory());
			InventoryBar->AddToPlayerScreen(InventoryBarZOrder);
		}
	}
}

void UASItemInteractionComponent::ActivateSlotFromKey(const int32 SlotIndex)
{
	if (IsInventoryOpen() || (GetASController() && GetASController()->IsInGameMenuOpen())) return;
	UASInventoryComponent* Inventory = GetPlayerInventory();
	UASItemInstance* Item = Inventory ? Inventory->GetItemAtSlot(SlotIndex) : nullptr;
	if (Item) RequestActivateSlot(SlotIndex, Item->GetInstanceId());
}

void UASItemInteractionComponent::RequestActivateSlot(const int32 SlotIndex, const FGuid ExpectedItem)
{
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (GetASController() && GetASController()->IsLocalController() && Inventory && ExpectedItem.IsValid()
		&& (Inventory->IsValidItemSlot(SlotIndex) || SlotIndex == UASInventoryComponent::WeaponSlotIndex
			|| SlotIndex == UASInventoryComponent::BagSlotIndex))
	{
		UASItemInstance* Item = Inventory->GetItemAtSlot(SlotIndex);
		UClass* UseClass = Item ? Item->GetItemDefinition()->UseAbility.Get() : nullptr;
		if (Item && Item->GetInstanceId() == ExpectedItem && UseClass && UseClass->IsChildOf(UASTargetedItemUseAbility::StaticClass()))
			CloseInventory();
		ServerActivateSlot(SlotIndex, ExpectedItem);
	}
}

bool UASItemInteractionComponent::HasSelectableRangedWeapon() const
{
	const UASInventoryComponent* Inventory = GetPlayerInventory();
	const UASRangedAttackProfile* Profile = Inventory ? Inventory->GetEquippedRangedProfile() : nullptr;
	return Profile && Inventory->SupportsAmmoSelection(*Profile) && !IsDeadPawn(GetASController());
}

bool UASItemInteractionComponent::RequestSelectAmmo(UASItemDefinition* Definition)
{
	const AASPlayerController* PC = GetASController();
	const UASInventoryComponent* Inventory = GetPlayerInventory();
	if (!PC || !PC->IsLocalController() || !Inventory || !Definition || IsDeadPawn(PC) || !Inventory->HasItem(Definition)) return false;
	const int32 Index = Inventory->GetAmmoChoices().IndexOfByKey(Definition);
	if (Index == INDEX_NONE) return false;
	ServerSelectAmmo(Index);
	return true;
}

void UASItemInteractionComponent::RequestCycleAmmo()
{
	const AASPlayerController* PC = GetASController();
	if (PC && PC->IsLocalController() && HasSelectableRangedWeapon()) ServerCycleAmmo();
}

void UASItemInteractionComponent::ServerSelectAmmo_Implementation(int32 Index)
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory(); Inventory && !IsDeadPawn(GetASController())
		&& Inventory->GetAmmoChoices().IsValidIndex(Index)) Inventory->TrySelectAmmo(Inventory->GetAmmoChoices()[Index]);
}

void UASItemInteractionComponent::ServerCycleAmmo_Implementation()
{
	if (HasSelectableRangedWeapon()) GetPlayerInventory()->CycleAmmo();
}

bool UASItemInteractionComponent::OpenAmmoWheel()
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || !HasSelectableRangedWeapon() || IsAmmoWheelOpen()
		|| !FSlateApplication::IsInitialized()) return false;
	UASInventoryComponent* Inventory = GetPlayerInventory();
	const UASAmmoCatalog* Catalog = Inventory ? Inventory->GetAmmoCatalog() : nullptr;
	if (!Catalog) return false;
	const FVector2D Cursor = FSlateApplication::Get().GetCursorPos();
	const auto Class = Catalog->WheelClass.LoadSynchronous();
	if (!Class) return false;
	AmmoWheel = CreateWidget<UASAmmoWheelWidget>(PC, Class);
	if (!AmmoWheel) return false;
	AmmoWheel->SetInventory(Inventory, this);
	if (!AmmoWheel->AddToPlayerScreen(Catalog->WheelZOrder))
	{
		AmmoWheel = nullptr;
		return false;
	}
	AmmoWheel->PlaceAtCursor(Cursor);
	return true;
}

void UASItemInteractionComponent::ConfirmAmmoWheel()
{
	if (IsAmmoWheelOpen() && FSlateApplication::IsInitialized())
		AmmoWheel->SelectAt(FSlateApplication::Get().GetCursorPos());
}

bool UASItemInteractionComponent::IsAmmoWheelOpen() const
{
	return IsValid(AmmoWheel) && AmmoWheel->IsInViewport();
}

void UASItemInteractionComponent::CloseAmmoWheel()
{
	if (AmmoWheel) AmmoWheel->RemoveFromParent();
	AmmoWheel = nullptr;
}

void UASItemInteractionComponent::ServerActivateSlot_Implementation(const int32 SlotIndex, const FGuid ExpectedItem)
{
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (!Inventory || (!Inventory->IsValidItemSlot(SlotIndex) && SlotIndex != UASInventoryComponent::WeaponSlotIndex
		&& SlotIndex != UASInventoryComponent::BagSlotIndex)) return;
	UASItemInstance* Item = Inventory->GetItemAtSlot(SlotIndex);
	if (!Item || Item->GetInstanceId() != ExpectedItem) return;
	if (Item->GetItemDefinition()->ItemType == EASItemType::Relic)
	{
		// 유물 아이템: 클릭할 때마다 장착/해제. 실패 이유를 인벤토리 피드백으로 보낸다.
		FText Error;
		if (!IsValid(GetASController()->GetPawn()) || !UASRelicComponent::ToggleRelicItem(Inventory, Item, Error))
		{
			ClientInventoryActionFailed(Error.IsEmpty() ? NSLOCTEXT("ASInventory", "RelicFailed", "유물을 장착할 수 없습니다.") : Error);
		}
		return;
	}
	if (!Inventory->UseItem(ExpectedItem, GetASController()->GetPawn()) && Item->GetItemDefinition()->ItemType == EASItemType::Bag)
		ClientInventoryActionFailed(NSLOCTEXT("ASInventory", "BagChangeFailed", "가방을 변경할 수 없습니다. 남은 보관 공간과 현재 상태를 확인하세요."));
}

void UASItemInteractionComponent::RequestSwapSlots(const int32 FromSlot, const int32 ToSlot,
	const FGuid ExpectedFrom, const FGuid ExpectedTo)
{
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (GetASController() && GetASController()->IsLocalController() && Inventory && ExpectedFrom.IsValid()
		&& (Inventory->IsValidItemSlot(FromSlot) || FromSlot == UASInventoryComponent::BagSlotIndex)
		&& (Inventory->IsValidItemSlot(ToSlot) || ToSlot == UASInventoryComponent::BagSlotIndex))
		ServerSwapSlots(FromSlot, ToSlot, ExpectedFrom, ExpectedTo);
}

void UASItemInteractionComponent::ServerSwapSlots_Implementation(const int32 FromSlot, const int32 ToSlot,
	const FGuid ExpectedFrom, const FGuid ExpectedTo)
{
	if (IsDeadPawn(GetASController())) return;
	if (UASInventoryComponent* Inventory = GetPlayerInventory())
		if (!Inventory->SwapSlots(FromSlot, ToSlot, ExpectedFrom, ExpectedTo))
			ClientInventoryActionFailed(NSLOCTEXT("ASInventory", "MoveFailed", "아이템을 이동할 수 없습니다. 슬롯의 아이템과 남은 공간을 확인하세요."));
}

void UASItemInteractionComponent::RequestDropSlot(const int32 SlotIndex, const FGuid ExpectedItem)
{
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (GetASController() && GetASController()->IsLocalController() && ExpectedItem.IsValid()
		&& Inventory && Inventory->IsValidItemSlot(SlotIndex)) ServerDropSlot(SlotIndex, ExpectedItem);
}

void UASItemInteractionComponent::RequestDropOneFromSlot(const int32 SlotIndex, const FGuid ExpectedItem)
{
	UASInventoryComponent* Inventory = GetPlayerInventory();
	if (GetASController() && GetASController()->IsLocalController() && ExpectedItem.IsValid()
		&& Inventory && Inventory->IsValidItemSlot(SlotIndex)) ServerDropOneFromSlot(SlotIndex, ExpectedItem);
}

void UASItemInteractionComponent::ServerDropOneFromSlot_Implementation(const int32 SlotIndex, const FGuid ExpectedItem)
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory())
		Inventory->DropOneFromSlot(SlotIndex, ExpectedItem, GetASController()->GetPawn());
}

void UASItemInteractionComponent::ServerDropSlot_Implementation(const int32 SlotIndex, const FGuid ExpectedItem)
{
	if (UASInventoryComponent* Inventory = GetPlayerInventory())
		Inventory->DropSlot(SlotIndex, ExpectedItem, GetASController()->GetPawn());
}

void UASItemInteractionComponent::ClientOpenLoot_Implementation(AASLootChest* Chest)
{
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController() || !IsValid(Chest) || !GetPlayerInventory()) return;
	CloseInventory();
	// Remove the previous widget without sending a close RPC for the newly accepted server context.
	if (IsValid(LootWidget))
	{
		LootWidget->OnLootClosed.RemoveDynamic(this, &UASItemInteractionComponent::HandleLootClosed);
		LootWidget->RemoveFromParent();
	}
	TSubclassOf<UASLootWidget> ActualClass = LootWidgetClass;
	if (!ActualClass) ActualClass = DefaultLootWidgetClass.LoadSynchronous();
	LootWidget = CreateWidget<UASLootWidget>(PC, ActualClass);
	if (!IsValid(LootWidget)) return;
	OpenChest = Chest;
	LootPawn = PC->GetPawn();
	LootWidget->SetLootContext(Chest->GetLootInventory(), GetPlayerInventory());
	LootWidget->OnLootClosed.AddUniqueDynamic(this, &UASItemInteractionComponent::HandleLootClosed);
	if (!LootWidget->AddToPlayerScreen(LootScreenZOrder))
	{
		HandleLootClosed();
		return;
	}
	if (!IsLootOpen()) return;
	FInputModeGameAndUI Mode;
	Mode.SetWidgetToFocus(LootWidget->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	Mode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(Mode);
}

bool UASItemInteractionComponent::IsLootOpen() const
{
	return IsValid(LootWidget) && LootWidget->IsInViewport();
}

bool UASItemInteractionComponent::IsOverLootPanel(const FVector2D& ScreenPosition) const
{
	const UWidget* Panel = IsLootOpen() ? LootWidget->GetWidgetFromName(TEXT("LootPanel")) : nullptr;
	return Panel && Panel->GetCachedGeometry().IsUnderLocation(ScreenPosition);
}

void UASItemInteractionComponent::CloseLoot()
{
	if (IsValid(LootWidget)) LootWidget->RemoveFromParent();
}

void UASItemInteractionComponent::HandleLootClosed()
{
	LootWidget = nullptr;
	OpenChest.Reset();
	LootPawn.Reset();
	AASPlayerController* PC = GetASController();
	if (!PC || !PC->IsLocalController()) return;
	ServerCloseLoot();
	FInputModeGameAndUI Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::LockAlways);
	Mode.SetHideCursorDuringCapture(false);
	PC->SetInputMode(Mode);
}

void UASItemInteractionComponent::ServerCloseLoot_Implementation()
{
	ServerOpenChest.Reset();
	ServerLootPawn.Reset();
}

void UASItemInteractionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseAmmoWheel();
	CloseInventory();
	InventoryPanel = nullptr;
	if (HoveredDroppedItem.IsValid()) HoveredDroppedItem->SetWorldHovered(false);
	HoveredDroppedItem.Reset();
	HoveredDroppedItemLabel.Reset();
	if (InventoryInput)
	{
		if (AASPlayerController* PC = GetASController()) PC->PopInputComponent(InventoryInput);
		InventoryInput->DestroyComponent();
		InventoryInput = nullptr;
	}
	if (InventoryBar)
	{
		InventoryBar->RemoveFromParent();
		InventoryBar = nullptr;
	}
	if (IsValid(LootWidget))
	{
		LootWidget->OnLootClosed.RemoveDynamic(this, &UASItemInteractionComponent::HandleLootClosed);
		LootWidget->RemoveFromParent();
		LootWidget = nullptr;
	}
	if (InventoryViewModel) InventoryViewModel->Shutdown();
	InventoryViewModel = nullptr;
	Super::EndPlay(EndPlayReason);
}

UASInventoryViewModel* UASItemInteractionComponent::GetInventoryViewModel()
{
	UASInventoryComponent* Source = GetPlayerInventory();
	if (!InventoryViewModel) InventoryViewModel = NewObject<UASInventoryViewModel>(this);
	if (InventoryViewModel->GetInventory() != Source)
		InventoryViewModel->Initialize(Source, Cast<APlayerController>(GetOwner()));
	return InventoryViewModel;
}
