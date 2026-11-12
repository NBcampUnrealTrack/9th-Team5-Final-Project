#include "Quests/UI/ASQuestInventoryWidget.h"
#include "Quests/UI/ASQuestEntryWidget.h"
#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"
#include "Components/PanelWidget.h"
#include "Items/UI/ASItemViewBinding.h"
UASQuestInventoryWidget::UASQuestInventoryWidget(const FObjectInitializer& Initializer):Super(Initializer)
{ EntryWidgetClass=FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Quests/UI/WBP_QuestEntry.WBP_QuestEntry_C")); }
void UASQuestInventoryWidget::NativeConstruct()
{
 if(!ViewModel) ViewModel=NewObject<UASQuestInventoryViewModel>(this);
 ViewModel->Initialize(GetOwningPlayer()); Super::NativeConstruct();
 ASItemViewBinding::Set(this,TEXT("QuestInventoryVM"),ViewModel);
 ViewModel->RemoveAllFieldValueChangedDelegates(this);
 ViewModel->AddFieldValueChangedDelegate(UASQuestInventoryViewModel::FFieldNotificationClassDescriptor::Presentation,
  INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,[this](UObject*,UE::FieldNotification::FFieldId){Refresh();}));
 Refresh();
}
void UASQuestInventoryWidget::NativeDestruct()
{
 if(ViewModel) { ViewModel->RemoveAllFieldValueChangedDelegates(this); ViewModel->Shutdown(); }
 Super::NativeDestruct();
}
void UASQuestInventoryWidget::Refresh()
{
 if(!EntriesPanel || !ViewModel) return;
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
