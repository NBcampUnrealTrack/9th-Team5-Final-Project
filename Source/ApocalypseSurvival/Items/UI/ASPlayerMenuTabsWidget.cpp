#include "Items/UI/ASPlayerMenuTabsWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Items/UI/ViewModels/ASPlayerMenuViewModel.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"

void UASPlayerMenuTabAction::Execute()
{
	if (Owner.IsValid()) Owner->RequestTab(Tab);
}

void UASPlayerMenuTabsWidget::NativeOnInitialized()
{
 Super::NativeOnInitialized();
 ViewModel=NewObject<UASPlayerMenuViewModel>(this);
 if (TabDefinitions.IsEmpty()) TabDefinitions = GetDefault<UASFrontendSettings>()->PlayerMenuTabs;
 ViewModel->SetTabDefinitions(TabDefinitions);
 ViewModel->Initialize(GetOwningPlayer(),EASPlayerMenuTab::Inventory);
 for (const auto& Definition : TabDefinitions)
 {
  auto* Button = Cast<UButton>(GetWidgetFromName(Definition.ButtonName));
  Buttons.Add(Button);
  Labels.Add(Cast<UTextBlock>(GetWidgetFromName(Definition.LabelName)));
  Indicators.Add(Cast<UBorder>(GetWidgetFromName(Definition.IndicatorName)));
  auto* Action = NewObject<UASPlayerMenuTabAction>(this);
  Action->Owner = this; Action->Tab = Definition.Tab;
  TabActions.Add(Action);
  if (Button) Button->OnClicked.AddUniqueDynamic(Action, &UASPlayerMenuTabAction::Execute);
 }
 if(auto* Exit=Cast<UButton>(GetWidgetFromName(CloseButtonName))) Exit->OnClicked.AddUniqueDynamic(this,&ThisClass::Close);
}

void UASPlayerMenuTabsWidget::NativeConstruct()
{
	ViewModel->Initialize(GetOwningPlayer(), ViewModel->GetScreen());
	Super::NativeConstruct();
	ASItemViewBinding::Set(this, TEXT("MenuVM"), ViewModel);
	ViewModel->RemoveAllFieldValueChangedDelegates(this);
	ViewModel->AddFieldValueChangedDelegate(UASPlayerMenuViewModel::FFieldNotificationClassDescriptor::Presentation,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this, [this](UObject*, UE::FieldNotification::FFieldId) { Refresh(); }));
	Refresh();
}

void UASPlayerMenuTabsWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

void UASPlayerMenuTabsWidget::ConfigureScreen(EASPlayerMenuTab Screen)
{
	if (ViewModel) ViewModel->Initialize(GetOwningPlayer(), Screen);
	Refresh();
}

void UASPlayerMenuTabsWidget::SetActiveTab(EASPlayerMenuTab Tab)
{
	if (ViewModel) ViewModel->SetActiveTab(Tab);
	Refresh();
}

void UASPlayerMenuTabsWidget::Refresh()
{
	if (!ViewModel) return;
	for (int32 Index = 0; Index < TabDefinitions.Num(); ++Index)
	{
		const auto* Entry = ViewModel->Presentation.Tabs.FindByPredicate([this, Index](const auto& Value) { return Value.Tab == TabDefinitions[Index].Tab; });
		if (!Entry) continue;
		if(Labels[Index]) Labels[Index]->SetText(Entry->Label);
		if(Indicators[Index]) Indicators[Index]->SetVisibility(Entry->bActive?ESlateVisibility::HitTestInvisible:ESlateVisibility::Hidden);
	}
}

void UASPlayerMenuTabsWidget::RequestTab(EASPlayerMenuTab Tab)
{
	if (ViewModel) ViewModel->RequestTab(Tab);
	OnTabSelected.Broadcast(Tab);
}

void UASPlayerMenuTabsWidget::Inventory() { ViewModel->RequestTab(EASPlayerMenuTab::Inventory); OnTabSelected.Broadcast(EASPlayerMenuTab::Inventory); }
void UASPlayerMenuTabsWidget::Quest() { ViewModel->RequestTab(EASPlayerMenuTab::Quest); OnTabSelected.Broadcast(EASPlayerMenuTab::Quest); }
void UASPlayerMenuTabsWidget::Modules() { ViewModel->RequestTab(EASPlayerMenuTab::Modules); OnTabSelected.Broadcast(EASPlayerMenuTab::Modules); }
void UASPlayerMenuTabsWidget::Crafting() { ViewModel->RequestTab(EASPlayerMenuTab::Crafting); OnTabSelected.Broadcast(EASPlayerMenuTab::Crafting); }
void UASPlayerMenuTabsWidget::Close() { ViewModel->RequestClose(); OnCloseRequested.Broadcast(); }
