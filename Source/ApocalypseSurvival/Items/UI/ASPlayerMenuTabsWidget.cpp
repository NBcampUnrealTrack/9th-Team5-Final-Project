#include "Items/UI/ASPlayerMenuTabsWidget.h"
#include "Items/UI/ASMenuStyle.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Items/UI/ViewModels/ASPlayerMenuViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"

void UASPlayerMenuTabsWidget::NativeOnInitialized()
{
 Super::NativeOnInitialized();
 ViewModel=NewObject<UASPlayerMenuViewModel>(this);
 ViewModel->Initialize(GetOwningPlayer(),EASPlayerMenuTab::Inventory);
 for(int32 Index=0;Index<4;++Index)
 {
  Buttons.Add(Cast<UButton>(GetWidgetFromName(*FString::Printf(TEXT("MenuTab%d"),Index))));
  Labels.Add(Cast<UTextBlock>(GetWidgetFromName(*FString::Printf(TEXT("MenuLabel%d"),Index))));
  Indicators.Add(Cast<UBorder>(GetWidgetFromName(*FString::Printf(TEXT("MenuIndicator%d"),Index))));
 }
 if(Buttons[0]) Buttons[0]->OnClicked.AddUniqueDynamic(this,&ThisClass::Inventory);
 if(Buttons[1]) Buttons[1]->OnClicked.AddUniqueDynamic(this,&ThisClass::Quest);
 if(Buttons[2]) Buttons[2]->OnClicked.AddUniqueDynamic(this,&ThisClass::Modules);
 if(Buttons[3]) Buttons[3]->OnClicked.AddUniqueDynamic(this,&ThisClass::Crafting);
 if(auto* Exit=Cast<UButton>(GetWidgetFromName(TEXT("MenuClose")))) Exit->OnClicked.AddUniqueDynamic(this,&ThisClass::Close);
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
	for (int32 Index = 0; Index < Buttons.Num() && ViewModel->Presentation.Tabs.IsValidIndex(Index); ++Index)
	{
		const FASPlayerMenuTabPresentation& Entry = ViewModel->Presentation.Tabs[Index];
		if(Labels[Index]) Labels[Index]->SetText(Entry.Label);
		if(Indicators[Index]) Indicators[Index]->SetVisibility(Entry.bActive?ESlateVisibility::HitTestInvisible:ESlateVisibility::Hidden);
	}
}

void UASPlayerMenuTabsWidget::Inventory() { ViewModel->RequestTab(EASPlayerMenuTab::Inventory); OnTabSelected.Broadcast(EASPlayerMenuTab::Inventory); }
void UASPlayerMenuTabsWidget::Quest() { ViewModel->RequestTab(EASPlayerMenuTab::Quest); OnTabSelected.Broadcast(EASPlayerMenuTab::Quest); }
void UASPlayerMenuTabsWidget::Modules() { ViewModel->RequestTab(EASPlayerMenuTab::Modules); OnTabSelected.Broadcast(EASPlayerMenuTab::Modules); }
void UASPlayerMenuTabsWidget::Crafting() { ViewModel->RequestTab(EASPlayerMenuTab::Crafting); OnTabSelected.Broadcast(EASPlayerMenuTab::Crafting); }
void UASPlayerMenuTabsWidget::Close() { ViewModel->RequestClose(); OnCloseRequested.Broadcast(); }
