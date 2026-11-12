#include "Items/Inventory/ASInventoryMutationPlan.h"

#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventorySlotPolicy.h"

EASInventoryExchangeResult FASInventoryMutationPlan::Build(const TArray<TObjectPtr<UASItemInstance>>& Items,
	int32 SlotLimit, const TArray<FASItemGrant>& Costs, const TArray<FASItemGrant>& Rewards,
	FASInventoryMutationPlan& OutPlan, int32 QuickSlots)
{
	return FASInventorySnapshot::Capture(Items, SlotLimit, QuickSlots).BuildPlan(Costs, Rewards, OutPlan);
}

FASInventorySnapshot FASInventorySnapshot::Capture(const TArray<TObjectPtr<UASItemInstance>>& Items, int32 SlotLimit, int32 QuickSlots)
{
	FASInventorySnapshot Snapshot;
	Snapshot.SlotLimit = SlotLimit;
	Snapshot.QuickSlotCount = QuickSlots;
	for (UASItemInstance* Item : Items)
	{
		if (!IsValid(Item) || !Item->IsValidItemInstance()) continue;
		Snapshot.OwnedCounts.FindOrAdd(Item->GetItemDefinition()) += Item->GetQuantity();
		if (Item->GetInventorySlot() >= 0)
			Snapshot.Stacks.Add({Item, Item->GetItemDefinition(), Item->GetQuantity(), Item->GetInventorySlot()});
	}
	return Snapshot;
}

EASInventoryExchangeResult FASInventorySnapshot::BuildPlan(const TArray<FASItemGrant>& Costs,
	const TArray<FASItemGrant>& Rewards, FASInventoryMutationPlan& OutPlan) const
{
	OutPlan = FASInventoryMutationPlan();
	FASInventoryMutationPlan Plan;
	TMap<UASItemDefinition*, int64> Required;
	for (const FASItemGrant& Cost : Costs)
	{
		if (!IsValid(Cost.ItemDefinition) || Cost.Quantity <= 0 || Cost.ItemDefinition->MaxStackSize < 1
			|| Cost.ItemDefinition->ItemType == EASItemType::Quest)
			return EASInventoryExchangeResult::InvalidRequest;
		int64& Total = Required.FindOrAdd(Cost.ItemDefinition);
		Total += Cost.Quantity;
		if (Total > MAX_int32) return EASInventoryExchangeResult::InvalidRequest;
	}
	for (const FASItemGrant& Reward : Rewards)
		if (!IsValid(Reward.ItemDefinition) || Reward.Quantity <= 0 || Reward.ItemDefinition->MaxStackSize < 1
			|| Reward.ItemDefinition->ItemType == EASItemType::Quest)
			return EASInventoryExchangeResult::InvalidRequest;

	TSet<int32> Occupied;
	for (const FStack& Stack : Stacks)
	{
		int32 Quantity = Stack.Quantity;
		if (int64* Remaining = Required.Find(Stack.Definition))
		{
			const int32 Consumed = static_cast<int32>(FMath::Min<int64>(Quantity, *Remaining));
			Quantity -= Consumed;
			*Remaining -= Consumed;
		}
		Plan.Quantities.Add(Stack.Instance, Quantity);
		if (Quantity > 0) Occupied.Add(Stack.Slot);
	}
	for (const auto& Entry : Required)
		if (Entry.Value > 0) return EASInventoryExchangeResult::MissingMaterials;

	for (const FASItemGrant& Reward : Rewards)
	{
		int32 Remaining = Reward.Quantity;
		for (const FStack& Stack : Stacks)
		{
			int32* Quantity = Plan.Quantities.Find(Stack.Instance);
			if (!Quantity || *Quantity <= 0 || Stack.Definition != Reward.ItemDefinition) continue;
			const int32 Added = FMath::Min(Remaining, FMath::Max(0, Reward.ItemDefinition->MaxStackSize - *Quantity));
			*Quantity += Added;
			Remaining -= Added;
		}
		for (FASInventoryPlannedStack& Stack : Plan.NewStacks)
		{
			if (Stack.Definition != Reward.ItemDefinition) continue;
			const int32 Added = FMath::Min(Remaining, Reward.ItemDefinition->MaxStackSize - Stack.Quantity);
			Stack.Quantity += Added;
			Remaining -= Added;
		}
		while (Remaining > 0)
		{
			int32 Slot = ASInventorySlotPolicy::FirstSlot(Reward.ItemDefinition, QuickSlotCount);
			while (Occupied.Contains(Slot)) ++Slot;
			if (SlotLimit > 0 && Slot >= SlotLimit) return EASInventoryExchangeResult::InventoryFull;
			FASInventoryPlannedStack& Stack = Plan.NewStacks.AddDefaulted_GetRef();
			Stack.Definition = Reward.ItemDefinition;
			Stack.Quantity = FMath::Min(Remaining, Reward.ItemDefinition->MaxStackSize);
			Stack.Slot = Slot;
			Occupied.Add(Slot);
			Remaining -= Stack.Quantity;
		}
	}
	OutPlan = MoveTemp(Plan);
	return EASInventoryExchangeResult::Success;
}
