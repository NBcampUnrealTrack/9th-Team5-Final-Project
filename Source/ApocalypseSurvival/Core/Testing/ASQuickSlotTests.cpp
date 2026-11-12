#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "AbilitySystemComponent.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Inventory/ASInventoryMutationPlan.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuickSlotStorageTest,
	"ApocalypseSurvival.Inventory.QuickSlotsAcceptUsableItems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASQuickSlotStorageTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	const auto MakeInventory = [&](bool bPlayer)
	{
		AActor* Owner = bPlayer ? World->SpawnActor<APlayerState>() : World->SpawnActor<AActor>();
		return NewObject<UASInventoryComponent>(Owner);
	};
	const auto MakeDefinition = [](EASItemType Type)
	{
		auto* Definition = NewObject<UASItemDefinition>();
		Definition->ItemType = Type;
		return Definition;
	};
	auto* Inventory = MakeInventory(true);
	auto* Material = MakeDefinition(EASItemType::CraftingMaterial);
	auto* Consumable = MakeDefinition(EASItemType::Consumable);
	auto* Weapon = MakeDefinition(EASItemType::Weapon);
	auto* Bag = MakeDefinition(EASItemType::Bag);
	TestEqual(TEXT("Grant material"), Inventory->AddItem(Material), 1);
	TestEqual(TEXT("Material skips quick slots"), Inventory->FindFirstItem(Material)->GetInventorySlot(), 10);
	TestEqual(TEXT("Grant consumable"), Inventory->AddItem(Consumable), 1);
	TestEqual(TEXT("Consumable uses quick slot"), Inventory->FindFirstItem(Consumable)->GetInventorySlot(), 0);
	TestEqual(TEXT("Grant weapon"), Inventory->AddItem(Weapon), 1);
	auto* WeaponItem = Inventory->FindFirstItem(Weapon);
	TestEqual(TEXT("Weapon uses quick slot"), WeaponItem->GetInventorySlot(), 1);
	TestTrue(TEXT("Weapon can move to storage"), Inventory->SwapSlots(1, 12, WeaponItem->GetInstanceId(), FGuid()));
	TestTrue(TEXT("Weapon can return to quick slot"), Inventory->SwapSlots(12, 1, WeaponItem->GetInstanceId(), FGuid()));
	TestEqual(TEXT("Grant bag"), Inventory->AddItem(Bag), 1);
	auto* BagItem = Inventory->FindFirstItem(Bag);
	TestEqual(TEXT("Bag uses quick slot"), BagItem->GetInventorySlot(), 2);
	TestTrue(TEXT("Bag can move to storage"), Inventory->SwapSlots(2, 11, BagItem->GetInstanceId(), FGuid()));
	TestTrue(TEXT("Bag can return to quick slot"), Inventory->SwapSlots(11, 4, BagItem->GetInstanceId(), FGuid()));
	auto* MaterialItem = Inventory->FindFirstItem(Material);
	auto* ConsumableItem = Inventory->FindFirstItem(Consumable);
	TestFalse(TEXT("Authority rejects material into empty quick slot"), Inventory->SwapSlots(10, 3, MaterialItem->GetInstanceId(), FGuid()));
	TestFalse(TEXT("Authority rejects reverse swap sending material into quick slot"), Inventory->SwapSlots(0, 10, ConsumableItem->GetInstanceId(), MaterialItem->GetInstanceId()));
	TestEqual(TEXT("Rejected swap preserves material position"), MaterialItem->GetInventorySlot(), 10);
	TestEqual(TEXT("Rejected swap preserves consumable position"), ConsumableItem->GetInventorySlot(), 0);
	TestTrue(TEXT("Consumable can move to storage"), Inventory->SwapSlots(0, 13, ConsumableItem->GetInstanceId(), FGuid()));
	TestTrue(TEXT("Consumable can return to quick slot"), Inventory->SwapSlots(13, 2, ConsumableItem->GetInstanceId(), FGuid()));

	TestEqual(TEXT("Fill remaining storage"), Inventory->AddItem(Material, 15), 15);
	TestEqual(TEXT("Empty quick slots cannot hold overflow materials"), Inventory->AddItem(Material), 0);
	TestEqual(TEXT("Consumables still fit in empty quick slots"), Inventory->AddItem(Consumable), 1);
	auto* Chest = MakeInventory(false);
	TestEqual(TEXT("Container grants material"), Chest->AddItem(Material), 1);
	TestEqual(TEXT("Container slot zero remains unrestricted"), Chest->FindFirstItem(Material)->GetInventorySlot(), 0);
	TestEqual(TEXT("Loot cannot use empty quick slots for material overflow"), Chest->TransferItemTo(Inventory, Chest->FindFirstItem(Material), 1), 0);
	TestEqual(TEXT("Failed loot preserves source quantity"), Chest->GetItemCount(Material), 1);

	FASItemGrant Cost; Cost.ItemDefinition = Consumable; Cost.Quantity = 1;
	FASItemGrant Reward; Reward.ItemDefinition = Material; Reward.Quantity = 1;
	TestEqual(TEXT("Crafting preview respects storage-only material capacity"), Inventory->CanExchangeItems({Cost}, {Reward}), EASInventoryExchangeResult::InventoryFull);
	TestEqual(TEXT("Crafting refuses atomically when only quick slots are free"), Inventory->TryExchangeItems({Cost}, {Reward}), EASInventoryExchangeResult::InventoryFull);
	TestEqual(TEXT("Failed crafting does not consume cost"), Inventory->GetItemCount(Consumable), 2);
	Reward.ItemDefinition = Weapon;
	TestEqual(TEXT("Weapon crafting preview accepts free quick slots"), Inventory->CanExchangeItems({Cost}, {Reward}), EASInventoryExchangeResult::Success);
	TestEqual(TEXT("Weapon crafting succeeds with full storage"), Inventory->TryExchangeItems({Cost}, {Reward}), EASInventoryExchangeResult::Success);
	TestEqual(TEXT("Crafted weapon granted"), Inventory->GetItemCount(Weapon), 2);
	FASInventoryMutationPlan Plan;
	TestEqual(TEXT("Initial reward planning succeeds"), FASInventoryMutationPlan::Build({}, 26, {}, {Reward}, Plan, 10), EASInventoryExchangeResult::Success);
	TestEqual(TEXT("Initial weapon reward uses quick slot"), Plan.NewStacks[0].Slot, 0);
	Reward.ItemDefinition = Bag;
	TestEqual(TEXT("Initial bag reward planning succeeds"), FASInventoryMutationPlan::Build({}, 26, {}, {Reward}, Plan, 10), EASInventoryExchangeResult::Success);
	TestEqual(TEXT("Initial bag reward uses quick slot"), Plan.NewStacks[0].Slot, 0);

	// Exercise the actual bag equipment path, including explicit quick-slot return positions.
	auto* Avatar = World->SpawnActor<APawn>();
	auto* ASC = NewObject<UAbilitySystemComponent>(Avatar);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Avatar, Avatar);
	auto* BagInventory = NewObject<UASInventoryComponent>(Avatar);
	TestEqual(TEXT("Grant two bags"), BagInventory->AddItem(Bag, 2), 2);
	auto* FirstBag = BagInventory->GetItemAtSlot(0);
	auto* SecondBag = BagInventory->GetItemAtSlot(1);
	TestTrue(TEXT("Equip bag from quick slot"), BagInventory->EquipBag(FirstBag->GetInstanceId(), Avatar));
	TestTrue(TEXT("Replace bag from quick slot"), BagInventory->EquipBag(SecondBag->GetInstanceId(), Avatar));
	TestEqual(TEXT("Replaced bag returns to source quick slot"), FirstBag->GetInventorySlot(), 1);
	TestTrue(TEXT("Unequip bag into explicit quick slot"), BagInventory->UnequipBag(Avatar, 3));
	TestEqual(TEXT("Unequipped bag occupies requested quick slot"), SecondBag->GetInventorySlot(), 3);
	TestEqual(TEXT("Bag removal restores base capacity"), BagInventory->GetMaxSlots(), 26);
	TestEqual(TEXT("Fill storage before unequipping"), BagInventory->AddItem(Material, 16), 16);
	TestTrue(TEXT("Equip with full storage"), BagInventory->EquipBag(FirstBag->GetInstanceId(), Avatar));
	TestTrue(TEXT("Unequip into free quick slot with full storage"), BagInventory->UnequipBag(Avatar, 0));
	TestEqual(TEXT("Bag preserved after full-storage unequip"), FirstBag->GetInventorySlot(), 0);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASInventoryStackSwapTest,
	"ApocalypseSurvival.Inventory.StackSwapPreservesQuantities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASInventoryStackSwapTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	APlayerState* Owner = World->SpawnActor<APlayerState>();
	auto* Inventory = NewObject<UASInventoryComponent>(Owner);
	auto* Definition = NewObject<UASItemDefinition>();
	Definition->ItemType = EASItemType::Consumable;
	Definition->MaxStackSize = 10;
	TestEqual(TEXT("Grant two full stacks"), Inventory->AddItem(Definition, 20), 20);
	auto* First = Inventory->GetItemAtSlot(0);
	auto* Second = Inventory->GetItemAtSlot(1);
	const FGuid FirstId = First->GetInstanceId(), SecondId = Second->GetInstanceId();
	TestTrue(TEXT("Full stacks can swap"), Inventory->SwapSlots(0, 1, FirstId, SecondId));
	TestEqual(TEXT("Full-stack swap preserves first identity"), Inventory->GetItemAtSlot(1), First);
	TestEqual(TEXT("Full-stack swap preserves second identity"), Inventory->GetItemAtSlot(0), Second);
	TestEqual(TEXT("Full-stack swap preserves total"), Inventory->GetItemCount(Definition), 20);
	// Continue from the actual positions even if the regression above is present.
	Inventory->RemoveItemInstance(First, 6);
	TestTrue(TEXT("Partial stack can swap with a full destination"), Inventory->SwapSlots(First->GetInventorySlot(), Second->GetInventorySlot(), FirstId, SecondId));
	TestEqual(TEXT("Partial source quantity preserved by swap"), First->GetQuantity(), 4);
	TestEqual(TEXT("Full destination quantity preserved by swap"), Second->GetQuantity(), 10);
	TestTrue(TEXT("Full source merges into a partial destination"), Inventory->SwapSlots(Second->GetInventorySlot(), First->GetInventorySlot(), SecondId, FirstId));
	TestEqual(TEXT("Merge fills destination to limit"), First->GetQuantity(), 10);
	TestEqual(TEXT("Merge keeps remainder in source"), Second->GetQuantity(), 4);
	TestEqual(TEXT("Partial merge preserves total"), Inventory->GetItemCount(Definition), 14);
	Inventory->RemoveItemInstance(First, 7);
	const int32 VacatedSlot = Second->GetInventorySlot();
	TestTrue(TEXT("Entire source can merge"), Inventory->SwapSlots(VacatedSlot, First->GetInventorySlot(), SecondId, FirstId));
	TestNull(TEXT("Consumed stack slot is empty"), Inventory->GetItemAtSlot(VacatedSlot));
	TestNull(TEXT("Consumed stack identity is removed"), Inventory->FindItemById(SecondId));
	TestEqual(TEXT("Entire merge preserves total"), Inventory->GetItemCount(Definition), 7);
	auto* OtherDefinition = NewObject<UASItemDefinition>();
	OtherDefinition->ItemType = EASItemType::Consumable;
	OtherDefinition->MaxStackSize = 10;
	Inventory->AddItem(OtherDefinition, 8);
	auto* Other = Inventory->FindFirstItem(OtherDefinition);
	TestTrue(TEXT("Different stackable item types swap"), Inventory->SwapSlots(First->GetInventorySlot(), Other->GetInventorySlot(), FirstId, Other->GetInstanceId()));
	TestEqual(TEXT("Different-type swap preserves first quantity"), First->GetQuantity(), 7);
	TestEqual(TEXT("Different-type swap preserves second quantity"), Other->GetQuantity(), 8);
	TestFalse(TEXT("Stale identities still reject without mutation"), Inventory->SwapSlots(First->GetInventorySlot(), Other->GetInventorySlot(), SecondId, Other->GetInstanceId()));
	World->DestroyWorld(false);
	return true;
}

#endif
