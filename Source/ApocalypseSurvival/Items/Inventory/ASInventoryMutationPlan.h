#pragma once

#include "CoreMinimal.h"
#include "Items/Data/ASItemGrant.h"
#include "Items/Inventory/ASInventoryExchangeTypes.h"

class UASItemInstance;
struct FASInventorySnapshot;

struct FASInventoryPlannedStack
{
	UASItemDefinition* Definition = nullptr;
	int32 Quantity = 0;
	int32 Slot = INDEX_NONE;
};

/** Read-only plan shared by initial grants and crafting. No UObject creation or live mutation. */
struct FASInventoryMutationPlan
{
	TMap<UASItemInstance*, int32> Quantities;
	TArray<FASInventoryPlannedStack> NewStacks;

	static EASInventoryExchangeResult Build(const TArray<TObjectPtr<UASItemInstance>>& Items, int32 SlotLimit,
		const TArray<FASItemGrant>& Costs, const TArray<FASItemGrant>& Rewards, FASInventoryMutationPlan& OutPlan, int32 QuickSlots = 0);
};

/** Capture once for a batch of recipe previews. BuildPlan is also the live exchange planner. */
struct FASInventorySnapshot
{
	static FASInventorySnapshot Capture(const TArray<TObjectPtr<UASItemInstance>>& Items, int32 SlotLimit, int32 QuickSlots = 0);
	EASInventoryExchangeResult BuildPlan(const TArray<FASItemGrant>& Costs, const TArray<FASItemGrant>& Rewards,
		FASInventoryMutationPlan& OutPlan) const;
	TMap<const UASItemDefinition*, int64> OwnedCounts;
private:
	struct FStack
	{
		UASItemInstance* Instance;
		UASItemDefinition* Definition;
		int32 Quantity;
		int32 Slot;
	};
	TArray<FStack> Stacks;
	int32 SlotLimit = 0;
	int32 QuickSlotCount = 0;
};
