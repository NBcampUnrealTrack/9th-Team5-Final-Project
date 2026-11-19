#include "Items/UI/ViewModels/ASPlayerMenuViewModel.h"
#include "Core/Framework/ASPlayerController.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Core/Settings/ASFrontendSettings.h"

void UASPlayerMenuViewModel::SetTabDefinitions(const TArray<FASPlayerMenuTabDefinition>& Definitions)
{
	TabDefinitions.Reset();
	TSet<EASPlayerMenuTab> Seen;
	for (const auto& Definition : Definitions)
	{
		if (!StaticEnum<EASPlayerMenuTab>()->IsValidEnumValue(static_cast<int64>(Definition.Tab))
			|| Seen.Contains(Definition.Tab) || Definition.ContentIndex < INDEX_NONE) continue;
		Seen.Add(Definition.Tab);
		TabDefinitions.Add(Definition);
	}
}

void UASPlayerMenuViewModel::Initialize(APlayerController* Controller, EASPlayerMenuTab Screen)
{
	Player = Controller;
	if (TabDefinitions.IsEmpty()) SetTabDefinitions(GetDefault<UASFrontendSettings>()->PlayerMenuTabs);
	ScreenTab = Screen == EASPlayerMenuTab::Crafting ? EASPlayerMenuTab::Crafting : EASPlayerMenuTab::Inventory;
	SetActiveTab(Screen);
}

void UASPlayerMenuViewModel::SetActiveTab(EASPlayerMenuTab Tab)
{
	const auto* Selected = TabDefinitions.FindByPredicate([Tab](const auto& Entry) { return Entry.Tab == Tab; });
	if (!Selected) return;
	FASPlayerMenuPresentation Value;
	Value.ActiveTab = Tab;
	Value.ContentIndex = Selected->ContentIndex;
	for (const auto& Definition : TabDefinitions)
	{
		FASPlayerMenuTabPresentation& Entry = Value.Tabs.AddDefaulted_GetRef();
		Entry.Tab = Definition.Tab; Entry.Label = Definition.Label; Entry.bActive = Entry.Tab == Tab;
	}
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}

void UASPlayerMenuViewModel::RequestTab(EASPlayerMenuTab Tab)
{
	if (!TabDefinitions.ContainsByPredicate([Tab](const auto& Entry) { return Entry.Tab == Tab; })) return;
	if (ScreenTab != EASPlayerMenuTab::Crafting && Tab != EASPlayerMenuTab::Crafting) { SetActiveTab(Tab); return; }
	if (ScreenTab == EASPlayerMenuTab::Crafting && Tab == EASPlayerMenuTab::Crafting) return;
	AASPlayerController* Controller = Cast<AASPlayerController>(Player.Get());
	if (!Controller) return;
	if (Tab == EASPlayerMenuTab::Crafting)
	{
		if (Controller->GetCraftingComponent() && !Controller->GetCraftingComponent()->IsCraftingOpen()) Controller->ToggleCrafting();
	}
	else if (UASItemInteractionComponent* Interaction = Controller->GetItemInteractionComponent()) Interaction->OpenInventoryMenuTab(Tab);
}

void UASPlayerMenuViewModel::RequestClose()
{
	AASPlayerController* Controller = Cast<AASPlayerController>(Player.Get());
	if (!Controller) return;
	if (ScreenTab == EASPlayerMenuTab::Crafting)
	{
		if (UASCraftingComponent* Crafting = Controller->GetCraftingComponent()) Crafting->CloseCrafting();
	}
	else if (UASItemInteractionComponent* Interaction = Controller->GetItemInteractionComponent()) Interaction->CloseInventory();
}
