#include "Items/UI/ASInventoryPanelWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Quests/UI/ASQuestInventoryWidget.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Items/UI/ViewModels/ASPlayerMenuViewModel.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/ScrollBox.h"
#include "Components/Spacer.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "InputCoreTypes.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/UI/ViewModels/ASInventoryViewModel.h"
#include "Items/UI/ASInventorySlotWidget.h"
#include "Items/UI/ASItemViewBinding.h"

UASInventoryPanelWidget::UASInventoryPanelWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	QuickSlotsPerRow = 10;
}

void UASInventoryPanelWidget::BuildSlotWidgets()
{
	if (!SlotsPanel || !QuickSlotsPanel || !EquipmentPanel) return;
	SlotsPanel->ClearChildren(); QuickSlotsPanel->ClearChildren(); EquipmentPanel->ClearChildren(); Slots.Reset();
	RenderedStorageCount = GetViewModel() ? GetViewModel()->Presentation.StorageSlotCount : UASInventoryComponent::BaseStorageSlotCount;
	auto AddSlot = [&](UUniformGridPanel* Grid, int32 Index, int32 Row, int32 Column)
	{
		UASInventorySlotWidget* Slot = CreateSlotWidget(Index);
		if (!Slot) return;
		Grid->AddChildToUniformGrid(Slot, Row, Column);
	};
	AddSlot(EquipmentPanel, UASInventoryComponent::WeaponSlotIndex, 0, 0);
	AddSlot(EquipmentPanel, UASInventoryComponent::BagSlotIndex, 1, 0);
	for (int32 Index = 0; Index < RenderedStorageCount; ++Index)
		AddSlot(SlotsPanel, UASInventoryComponent::QuickSlotCount + Index, Index / FMath::Max(1, StorageColumns), Index % FMath::Max(1, StorageColumns));
	for (int32 Index = 0; Index < UASInventoryComponent::QuickSlotCount; ++Index)
		AddSlot(QuickSlotsPanel, Index, Index / FMath::Max(1, QuickSlotsPerRow), Index % FMath::Max(1, QuickSlotsPerRow));
}

void UASInventoryPanelWidget::RefreshSlots()
{
	const FASInventoryPresentation P = GetViewModel() ? GetViewModel()->Presentation : FASInventoryPresentation();
	if (P.StorageSlotCount != RenderedStorageCount) BuildSlotWidgets();
	Super::RefreshSlots();
	if (!ASItemViewBinding::HasView(this))
	{
		if (CapacityText) CapacityText->SetText(P.Capacity);
		if (FeedbackText) FeedbackText->SetText(P.Feedback);
	}
}

UWidget* UASInventoryPanelWidget::GetInventoryBounds() const { return WindowFrame; }

void UASInventoryPanelWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	if (MenuTabs) MenuTabs->ConfigureScreen(EASPlayerMenuTab::Inventory);
	if (GetViewModel()) GetViewModel()->ClearFeedback();
	if (MenuTabs && MenuTabs->GetViewModel())
	{
		UASPlayerMenuViewModel* Menu = MenuTabs->GetViewModel();
		Menu->RemoveAllFieldValueChangedDelegates(this);
		Menu->AddFieldValueChangedDelegate(UASPlayerMenuViewModel::FFieldNotificationClassDescriptor::Presentation,
			INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this, [this](UObject*, UE::FieldNotification::FFieldId) { RefreshMenuContent(); }));
	}
	ShowInventoryTab();
	RefreshMenuContent();
}

void UASInventoryPanelWidget::NativeDestruct()
{
	if (MenuTabs && MenuTabs->GetViewModel()) MenuTabs->GetViewModel()->RemoveAllFieldValueChangedDelegates(this);
	if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this, &ThisClass::Close);
	if (CraftingButton) CraftingButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenCrafting);
	Super::NativeDestruct();
}

FReply UASInventoryPanelWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	AASPlayerController* PC = Cast<AASPlayerController>(GetOwningPlayer());
	if (PC && PC->IsCraftingToggleKey(Event.GetKey()))
	{
		if (!Event.IsRepeat()) PC->ToggleCrafting();
		return FReply::Handled();
	}
	if (PC && PC->IsMenuShortcutKey(EASMenuShortcut::ToggleQuestJournal, Event.GetKey()))
	{
		if (!Event.IsRepeat()) PC->ToggleQuestJournal();
		return FReply::Handled();
	}
	if (Event.GetKey() == EKeys::Escape || (PC && PC->IsInventoryToggleKey(Event.GetKey())))
	{
		if (!Event.IsRepeat()) Close();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UASInventoryPanelWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	return FReply::Handled();
}

void UASInventoryPanelWidget::Close()
{
	if (GetViewModel()) GetViewModel()->CloseInventory();
}

void UASInventoryPanelWidget::OpenCrafting()
{
	if (GetViewModel()) GetViewModel()->OpenCrafting();
}

TSharedRef<SWidget> UASInventoryPanelWidget::RebuildWidget()
{
	return Super::RebuildWidget();
}

void UASInventoryPanelWidget::ShowInventoryTab()
{
	SelectMenuTab(EASPlayerMenuTab::Inventory);
}

void UASInventoryPanelWidget::ShowQuestTab()
{
	SelectMenuTab(EASPlayerMenuTab::Quest);
}

void UASInventoryPanelWidget::SelectMenuTab(EASPlayerMenuTab Tab)
{
	if (MenuTabs && MenuTabs->GetViewModel()) MenuTabs->GetViewModel()->RequestTab(Tab);
}

void UASInventoryPanelWidget::RefreshMenuContent()
{
	if (!TabContent || !MenuTabs || !MenuTabs->GetViewModel()) return;
	const int32 Index = MenuTabs->GetViewModel()->Presentation.ContentIndex;
	if (Index >= 0 && Index < TabContent->GetNumWidgets()) TabContent->SetActiveWidgetIndex(Index);
}

EASPlayerMenuTab UASInventoryPanelWidget::GetSelectedMenuTab() const
{
	return MenuTabs && MenuTabs->GetViewModel() ? MenuTabs->GetViewModel()->Presentation.ActiveTab : EASPlayerMenuTab::Inventory;
}
