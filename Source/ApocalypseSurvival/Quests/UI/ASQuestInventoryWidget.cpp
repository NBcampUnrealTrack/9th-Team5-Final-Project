#include "Quests/UI/ASQuestInventoryWidget.h"
#include "Quests/UI/ASQuestEntryWidget.h"
#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"
#include "Components/PanelWidget.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Items/UI/ASMenuStyle.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
UASQuestInventoryWidget::UASQuestInventoryWidget(const FObjectInitializer& Initializer):Super(Initializer)
{ EntryWidgetClass=FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Quests/UI/WBP_QuestEntry.WBP_QuestEntry_C")); }
void UASQuestInventoryWidget::NativeConstruct()
{
 if(!ViewModel) ViewModel=NewObject<UASQuestInventoryViewModel>(this);
 ViewModel->Initialize(GetOwningPlayer()); Super::NativeConstruct();
 ASItemViewBinding::Set(this,TEXT("QuestInventoryVM"),ViewModel);
 if(InProgressTabButton) InProgressTabButton->OnClicked.AddUniqueDynamic(this,&ThisClass::ShowInProgress);
 if(CompletedTabButton) CompletedTabButton->OnClicked.AddUniqueDynamic(this,&ThisClass::ShowCompleted);
 ViewModel->RemoveAllFieldValueChangedDelegates(this);
 ViewModel->AddFieldValueChangedDelegate(UASQuestInventoryViewModel::FFieldNotificationClassDescriptor::Presentation,
  INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,[this](UObject*,UE::FieldNotification::FFieldId){Refresh();}));
 Refresh();
}
void UASQuestInventoryWidget::NativeDestruct()
{
 if(ViewModel) { ViewModel->RemoveAllFieldValueChangedDelegates(this); ViewModel->Shutdown(); }
 if(InProgressTabButton) InProgressTabButton->OnClicked.RemoveDynamic(this,&ThisClass::ShowInProgress);
 if(CompletedTabButton) CompletedTabButton->OnClicked.RemoveDynamic(this,&ThisClass::ShowCompleted);
 Super::NativeDestruct();
}
void UASQuestInventoryWidget::Refresh()
{
 if(!EntriesPanel || !ViewModel) return;
 const auto& Presentation=ViewModel->Presentation;
 const bool bCompleted=Presentation.SelectedTab==EASQuestJournalTab::Completed;
 if(InProgressTabButton) InProgressTabButton->SetBackgroundColor(bCompleted?FLinearColor(.55f,.55f,.55f):FLinearColor::White);
 if(CompletedTabButton) CompletedTabButton->SetBackgroundColor(bCompleted?FLinearColor::White:FLinearColor(.55f,.55f,.55f));
 if(InProgressTabText) InProgressTabText->SetColorAndOpacity(bCompleted?ASMenuStyle::Muted:ASMenuStyle::Accent);
 if(CompletedTabText) CompletedTabText->SetColorAndOpacity(bCompleted?ASMenuStyle::Accent:ASMenuStyle::Muted);
 if(InProgressTabText) InProgressTabText->SetText(FText::Format(NSLOCTEXT("QuestUI","ActiveTabCount","진행 중 ({0})"),FText::AsNumber(Presentation.InProgressCount)));
 if(CompletedTabText) CompletedTabText->SetText(FText::Format(NSLOCTEXT("QuestUI","CompletedTabCount","완료 ({0})"),FText::AsNumber(Presentation.CompletedCount)));
 const auto& Data=ViewModel->Presentation.Entries;
 if(Widgets.Num()!=Data.Num())
 {
  const auto Class=EntryWidgetClass.LoadSynchronous(); if(!Class) return;
  EntriesPanel->ClearChildren(); Widgets.Reset(); Entries.Reset();
  for(int32 Index=0;Index<Data.Num();++Index)
  {
   auto* Model=NewObject<UASQuestEntryViewModel>(this); Entries.Add(Model);
   auto* Widget=CreateWidget<UASQuestEntryWidget>(GetOwningPlayer(),Class); Widgets.Add(Widget);
   Widget->SetViewModel(Model); EntriesPanel->AddChild(Widget);
  }
 }
 for(int32 Index=0;Index<Data.Num();++Index) Entries[Index]->SetEntry(Data[Index]);
}

void UASQuestInventoryWidget::ShowInProgress()
{
 if(ViewModel) ViewModel->SelectTab(EASQuestJournalTab::InProgress);
 if(EntriesPanel) if(auto* Scroll=Cast<UScrollBox>(EntriesPanel->GetParent())) Scroll->ScrollToStart();
}
void UASQuestInventoryWidget::ShowCompleted()
{
 if(ViewModel) ViewModel->SelectTab(EASQuestJournalTab::Completed);
 if(EntriesPanel) if(auto* Scroll=Cast<UScrollBox>(EntriesPanel->GetParent())) Scroll->ScrollToStart();
}
