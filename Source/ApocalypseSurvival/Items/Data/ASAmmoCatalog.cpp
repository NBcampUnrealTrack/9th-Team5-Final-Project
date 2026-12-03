#include "Items/Data/ASAmmoCatalog.h"

#include "Core/Settings/ASFrontendSettings.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/UI/ASAmmoWheelWidget.h"
#include "Particles/ParticleSystem.h"

UASAmmoCatalog* UASAmmoCatalog::LoadConfigured()
{
	return GetDefault<UASFrontendSettings>()->AmmoCatalog.LoadSynchronous();
}

TArray<FSoftObjectPath> UASAmmoCatalog::GetImpactVisualPaths(const bool bIncludeVolumes) const
{
	TArray<FSoftObjectPath> Paths;
	for (const auto& [Element, Visual] : ImpactVisuals)
	{
		if (!Visual.Effect.IsNull()) Paths.AddUnique(Visual.Effect.ToSoftObjectPath());
		if (bIncludeVolumes && !Visual.VolumeEffectClass.IsNull()) Paths.AddUnique(Visual.VolumeEffectClass.ToSoftObjectPath());
	}
	return Paths;
}

void UASAmmoCatalog::PrefetchVolumeImpacts() const
{
	for (const auto& Entry : ImpactVisuals)
	{
		Entry.Value.PrefetchVolumeStart();
	}
}

bool UASAmmoCatalog::HasValidChoices() const
{
	if (Choices.IsEmpty() || Choices.Num() > UASAmmoWheelWidget::AuthoredSectorCount)
	{
		return false;
	}
	TSet<const UASItemDefinition*> Unique;
	for (const UASItemDefinition* Definition : Choices)
	{
		if (!Definition || Definition->ItemType != EASItemType::Ammo || Unique.Contains(Definition))
		{
			return false;
		}
		Unique.Add(Definition);
	}
	return true;
}

#if WITH_EDITOR
#include "Misc/DataValidation.h"

EDataValidationResult UASAmmoCatalog::IsDataValid(FDataValidationContext& Context) const
{
	if (!HasValidChoices())
	{
		Context.AddError(NSLOCTEXT("ASAmmo", "InvalidChoices", "Set one unique ammo item per authored wheel sector, starting with basic ammo."));
		return EDataValidationResult::Invalid;
	}
	if (!ShortcutKey.IsValid() || WheelClass.IsNull())
	{
		Context.AddError(NSLOCTEXT("ASAmmo", "InvalidWheel", "Set an ammo shortcut key and a wheel Widget Blueprint."));
		return EDataValidationResult::Invalid;
	}
	return Super::IsDataValid(Context) == EDataValidationResult::Invalid ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
