#include "Items/UI/ViewModels/ASAmmoWheelViewModel.h"

#include "Engine/Texture2D.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/UI/ASAmmoWheelWidget.h"

bool FASAmmoWheelOption::operator==(const FASAmmoWheelOption& Other) const
{
	return Icon == Other.Icon && Name.EqualTo(Other.Name) && Count.EqualTo(Other.Count) && bAvailable == Other.bAvailable;
}

bool FASAmmoWheelPresentation::operator==(const FASAmmoWheelPresentation& Other) const
{
	return Options == Other.Options && Selected == Other.Selected && Hovered == Other.Hovered
		&& Name.EqualTo(Other.Name) && Status.EqualTo(Other.Status);
}

void UASAmmoWheelViewModel::Initialize(UASInventoryComponent* Source, UASItemInteractionComponent* Actions)
{
	Shutdown();
	Inventory = Source;
	Interaction = Actions;
	if (Source) Source->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	Refresh();
}

void UASAmmoWheelViewModel::Shutdown()
{
	if (Inventory.IsValid()) Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::Refresh);
	Inventory.Reset();
	Interaction.Reset();
	HoveredIndex = INDEX_NONE;
}

int32 UASAmmoWheelViewModel::FindSector(FVector2D Position, int32 Count)
{
	const double RadiusSquared = Position.SizeSquared();
	const UASAmmoCatalog* Catalog = UASAmmoCatalog::LoadConfigured();
	const double DeadZone = Catalog ? FMath::Clamp(Catalog->SelectionDeadZone, 0.f, 1.f) : 0.0;
	if (Count <= 0 || !FMath::IsFinite(RadiusSquared) || RadiusSquared <= FMath::Square(DeadZone)) return INDEX_NONE;
	const double Turn = FMath::Atan2(Position.X, -Position.Y) / (2.0 * UE_DOUBLE_PI);
	return FMath::FloorToInt((Turn + 1) * Count + .5) % Count;
}

void UASAmmoWheelViewModel::Hover(FVector2D Position)
{
	const int32 Sector = FindSector(Position, UASAmmoWheelWidget::AuthoredSectorCount);
	const int32 Index = Presentation.Options.IsValidIndex(Sector) ? Sector : INDEX_NONE;
	if (HoveredIndex == Index) return;
	HoveredIndex = Index;
	Refresh();
}

void UASAmmoWheelViewModel::Choose(FVector2D Position)
{
	Hover(Position);
	UASItemInteractionComponent* Actions = Interaction.Get();
	if (!Actions || !Inventory.IsValid() || !Presentation.Options.IsValidIndex(HoveredIndex)
		|| !Presentation.Options[HoveredIndex].bAvailable) return;
	if (Actions->RequestSelectAmmo(Inventory->GetAmmoChoices()[HoveredIndex])) Actions->CloseAmmoWheel();
}

void UASAmmoWheelViewModel::Refresh()
{
	FASAmmoWheelPresentation Next;
	if (const UASInventoryComponent* Source = Inventory.Get())
	{
		const auto& Choices = Source->GetAmmoChoices();
		const UASAmmoCatalog* Catalog = Source->GetAmmoCatalog();
		Next.Selected = Choices.IndexOfByKey(Source->GetSelectedAmmo());
		Next.Hovered = HoveredIndex;
		for (const UASItemDefinition* Ammo : Choices)
		{
			FASAmmoWheelOption& Option = Next.Options.AddDefaulted_GetRef();
			if (!Ammo) continue;
			const int32 Count = Source->GetItemCount(Ammo);
			Option.Name = Ammo == Choices[0] && Catalog && !Catalog->StandardAmmoLabel.IsEmpty()
				? Catalog->StandardAmmoLabel : Ammo->DisplayName;
			Option.Icon = Ammo->Icon.Get();
			Option.Count = Count > 999 ? NSLOCTEXT("ASAmmoWheel", "Overflow", "999+") : FText::AsNumber(Count);
			Option.bAvailable = Count > 0;
		}
		const int32 Focused = Next.GetFocusedIndex();
		if (Next.Options.IsValidIndex(Focused))
		{
			const FASAmmoWheelOption& Option = Next.Options[Focused];
			Next.Name = Option.Name;
			if (!Option.bAvailable) Next.Status = NSLOCTEXT("ASAmmoWheel", "Empty", "보유 없음");
			else if (Focused == Next.Selected) Next.Status = NSLOCTEXT("ASAmmoWheel", "Selected", "사용 중");
			else if (Catalog) Next.Status = FText::Format(NSLOCTEXT("ASAmmoWheel", "ChooseWithKey", "{0}를 놓아 선택"),
				Catalog->ShortcutKey.GetDisplayName());
		}
	}
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, MoveTemp(Next));
}
