#pragma once

#include "Items/Data/ASItemDefinition.h"

namespace ASInventorySlotPolicy
{
// Eligibility describes the item type, not temporary cooldown, health or quantity conditions.
inline int32 FirstSlot(const UASItemDefinition* Definition, int32 QuickSlots)
{
	return Definition && (Definition->ItemType == EASItemType::Consumable
		|| Definition->ItemType == EASItemType::Weapon
		|| Definition->ItemType == EASItemType::Bag) ? 0 : QuickSlots;
}

inline bool Allows(const UASItemDefinition* Definition, int32 Slot, int32 QuickSlots)
{
	return IsValid(Definition) && Slot >= FirstSlot(Definition, QuickSlots);
}
}
