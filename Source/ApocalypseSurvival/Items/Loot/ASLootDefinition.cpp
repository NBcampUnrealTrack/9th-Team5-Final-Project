#include "Items/Loot/ASLootDefinition.h"

#include "Items/Data/ASItemDefinition.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/Loot/ASLootValidation.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Misc/DelayedAutoRegister.h"
#include "UObject/CoreRedirects.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

namespace
{
	// Keep existing assets readable without retaining Common as a selectable tier.
	FDelayedAutoRegisterHelper RegisterLootRarityRedirect(EDelayedRegisterRunPhase::ObjectSystemReady, []
	{
		const FString EnumPath = TEXT("/Script/ApocalypseSurvival.EASLootRarity");
		FCoreRedirect Redirect(ECoreRedirectFlags::Type_Enum, EnumPath, EnumPath);
		Redirect.ValueChanges.Add(TEXT("Common"), TEXT("Uncommon"));
		Redirect.ValueChanges.Add(TEXT("EASLootRarity::Common"), TEXT("EASLootRarity::Uncommon"));
		const TArray<FCoreRedirect> Redirects = { Redirect };
		FCoreRedirects::AddRedirectList(Redirects, TEXT("ASItemRarity"));
	});
}

bool FASLootPoolEntry::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!FASLootValidation::ValidateItem(ItemDefinition, OutError)) return false;
	if (!FMath::IsFinite(Weight) || Weight < 0.0f
		|| MinQuantity < 1 || MaxQuantity < MinQuantity)
	{
		OutError = TEXT("Candidates require a valid item, finite nonnegative weight, and 1 <= MinQuantity <= MaxQuantity.");
		return false;
	}
	return true;
}

bool FASLootChestPresetRow::ResolveRandomEntries(TArray<FASLootPoolEntry>& OutEntries, FString& OutError) const
{
	OutEntries.Reset();
	OutError.Reset();
	if (!RandomPool)
	{
		if (MaxRollCount == 0) return true;
		OutError = TEXT("Random rolls require an FASLootPoolEntry candidate DataTable.");
		return false;
	}
	if (RandomPool->GetRowStruct() != FASLootPoolEntry::StaticStruct())
	{
		OutError = TEXT("RandomPool must be a DataTable using FASLootPoolEntry rows.");
		return false;
	}

	TArray<FName> Rows = RandomPool->GetRowNames();
	Rows.Sort(FNameLexicalLess());
	TArray<FASLootPoolEntry> Resolved;
	TSet<FName> ItemIds;
	for (const FName RowName : Rows)
	{
		const FASLootPoolEntry* Entry = RandomPool->FindRow<FASLootPoolEntry>(RowName, TEXT("ResolveLootCandidates"), false);
		if (!Entry || !Entry->Validate(OutError))
		{
			OutError = FString::Printf(TEXT("Candidate row '%s': %s"), *RowName.ToString(),
				OutError.IsEmpty() ? TEXT("Unreadable row.") : *OutError);
			return false;
		}
		if (ItemIds.Contains(Entry->ItemDefinition->ItemId))
		{
			OutError = FString::Printf(TEXT("Duplicate candidate ItemId: %s."), *Entry->ItemDefinition->ItemId.ToString());
			return false;
		}
		ItemIds.Add(Entry->ItemDefinition->ItemId);
		Resolved.Add(*Entry);
	}
	OutEntries = MoveTemp(Resolved);
	return true;
}

FLinearColor FASLootRarityAppearanceRow::GetResolvedColor() const
{
	if (bOverrideColor) return ColorOverride;
	return GetLootRarityColor(Rarity);
}

bool FASLootRarityAppearanceRow::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!IsValidLootRarity(Rarity))
	{
		OutError = TEXT("Appearance rarity must be Uncommon, Rare, Epic, or Legendary.");
		return false;
	}
	const bool bColorFinite = FMath::IsFinite(ColorOverride.R) && FMath::IsFinite(ColorOverride.G)
		&& FMath::IsFinite(ColorOverride.B) && FMath::IsFinite(ColorOverride.A);
	if (MaterialIndex < 0 || (bOverrideColor && !bColorFinite))
	{
		OutError = TEXT("Appearance material index must be nonnegative and color override must be finite.");
		return false;
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult FASLootRarityAppearanceRow::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (!Validate(Error)) { Context.AddError(FText::FromString(Error)); return EDataValidationResult::Invalid; }
	return EDataValidationResult::Valid;
}
#endif

bool FASLootChestPresetRow::Validate(FString& OutError) const
{
	OutError.Reset();
	if (!IsValidLootRarity(Rarity))
	{
		OutError = TEXT("Chest rarity must be Uncommon, Rare, Epic, or Legendary.");
		return false;
	}
	if (!ChestClass || ChestClass->HasAnyClassFlags(CLASS_Abstract))
	{
		OutError = TEXT("Preset requires a concrete ChestClass.");
		return false;
	}
	if (MinRollCount < 0 || MaxRollCount < MinRollCount || MaxRollCount > 10000)
	{
		OutError = TEXT("Roll counts must satisfy 0 <= MinRollCount <= MaxRollCount <= 10000.");
		return false;
	}
	if (Contents > EASLootChestContents::Weapon || !FMath::IsFinite(WeaponUpgradeChance)
		|| WeaponUpgradeChance < 0.0f || WeaponUpgradeChance > 1.0f
		|| (WeaponUpgradeChance > 0.0f && (Contents != EASLootChestContents::Weapon || Rarity > EASLootRarity::Rare)))
	{
		OutError = TEXT("Only white and blue weapon chests may have a finite upgrade chance between zero and one.");
		return false;
	}
	if (Contents != EASLootChestContents::Mixed && (RelicChance != 0.0f || MinRollCount < 1 || !FixedItems.IsEmpty()))
	{
		OutError = TEXT("Specialized chests require at least one random roll and cannot grant fixed items or relics.");
		return false;
	}
	if (Contents == EASLootChestContents::Weapon && (MinRollCount != 1 || MaxRollCount != 1
		|| !CategoryWeights.IsEmpty() || !TagWeights.IsEmpty()))
	{
		OutError = TEXT("A weapon chest draws exactly one weapon with no category or tag modifiers.");
		return false;
	}
	TMap<FName, const UASItemDefinition*> Ids;
	if (!FASLootValidation::ValidateGrants(FixedItems, OutError)) return false;
	for (const FASItemGrant& Grant : FixedItems)
	{
		Ids.Add(Grant.ItemDefinition->ItemId, Grant.ItemDefinition);
	}
	for (const auto& Weight : CategoryWeights)
	{
		if ((Weight.Key != EASItemType::Weapon && Weight.Key != EASItemType::Ammo
			&& Weight.Key != EASItemType::Consumable && Weight.Key != EASItemType::CraftingMaterial
			&& Weight.Key != EASItemType::Bag)
			|| !FMath::IsFinite(Weight.Value) || Weight.Value < 0.0f)
		{
			OutError = TEXT("Category weights require a valid category and finite nonnegative multiplier.");
			return false;
		}
	}
	for (const FASLootTagWeight& Weight : TagWeights)
	{
		if (!Weight.ItemTag.IsValid() || !FMath::IsFinite(Weight.Multiplier) || Weight.Multiplier < 0.0f)
		{
			OutError = TEXT("Tag weights require a valid tag and finite nonnegative multiplier.");
			return false;
		}
	}
	TArray<FASLootPoolEntry> Entries;
	if (!ResolveRandomEntries(Entries, OutError)) return false;
	bool bHasWeaponAtRarity = false;
	bool bHasUpgradedWeapon = false;
	for (const FASLootPoolEntry& Entry : Entries)
	{
		const UASItemDefinition& Item = *Entry.ItemDefinition;
		if ((Contents == EASLootChestContents::Ammo && Item.ItemType != EASItemType::Ammo)
			|| (Contents == EASLootChestContents::Medical && (Item.ItemType != EASItemType::Consumable || Item.RecoveryResources.IsEmpty()))
			|| (Contents == EASLootChestContents::Weapon && (Item.ItemType != EASItemType::Weapon || Entry.MaxQuantity != 1)))
		{
			OutError = FString::Printf(TEXT("Item '%s' does not belong in this specialized chest."), *Item.ItemId.ToString());
			return false;
		}
		bHasWeaponAtRarity |= Entry.Weight > 0.0f && Item.Rarity == Rarity;
		bHasUpgradedWeapon |= Entry.Weight > 0.0f && Item.Rarity == GetWeaponUpgradeRarity();
		const UASItemDefinition* const* Existing = Ids.Find(Entry.ItemDefinition->ItemId);
		if (Existing && *Existing != Entry.ItemDefinition)
		{
			OutError = TEXT("Fixed items and candidate items disagree on an ItemId.");
			return false;
		}
	}
	if (Contents == EASLootChestContents::Weapon && (!bHasWeaponAtRarity || (WeaponUpgradeChance > 0.0f && !bHasUpgradedWeapon)))
	{
		OutError = TEXT("The weapon pool must include a positive-weight weapon for each rarity the chest can roll.");
		return false;
	}
	return true;
}

EASLootRarity FASLootChestPresetRow::GetWeaponUpgradeRarity() const
{
	return Rarity == EASLootRarity::Uncommon ? EASLootRarity::Rare : EASLootRarity::Epic;
}

#if WITH_EDITOR
EDataValidationResult FASLootPoolEntry::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (!Validate(Error)) { Context.AddError(FText::FromString(Error)); return EDataValidationResult::Invalid; }
	return EDataValidationResult::Valid;
}

EDataValidationResult FASLootChestPresetRow::IsDataValid(FDataValidationContext& Context) const
{
	FString Error;
	if (!Validate(Error)) { Context.AddError(FText::FromString(Error)); return EDataValidationResult::Invalid; }
	return EDataValidationResult::Valid;
}
#endif
