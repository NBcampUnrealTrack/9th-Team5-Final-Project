#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ViewModels/ASModuleLoadoutViewModel.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ASModuleEntryWidget.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Components/PanelWidget.h"
#include "Components/StackBox.h"
#include "Components/StackBoxSlot.h"
#include "Components/Border.h"
UASModuleLoadoutWidget::UASModuleLoadoutWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
 EntryWidgetClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Modules/UI/WBP_ModuleLoadoutEntry.WBP_ModuleLoadoutEntry_C"));
}
void UASModuleLoadoutWidget::NativePreConstruct()
{
 Super::NativePreConstruct();
 if(auto* Stack=Cast<UStackBox>(SlotsPanel)) Stack->SetOrientation(LayoutOrientation);
}
void UASModuleLoadoutWidget::SetLayoutOrientation(EOrientation Orientation)
{
 LayoutOrientation=Orientation;
 if(auto* Stack=Cast<UStackBox>(SlotsPanel)) Stack->SetOrientation(Orientation);
}
void UASModuleLoadoutWidget::NativeConstruct()
{
 if (!ViewModel) ViewModel = NewObject<UASModuleLoadoutViewModel>(this);
 ViewModel->OnSlotSelected.BindWeakLambda(this,[this](int32 Index)
 {
  DetailSlot=Index;
  if(!bSidebarLayout) ViewModel->SetHighlightedSlot(Index);
  Refresh();
  OnSlotSelected.ExecuteIfBound(Index);
 });
 ViewModel->Initialize(GetOwningPlayer());
 ViewModel->SetHighlightedSlot(HighlightedSlot);
 ViewModel->SetSlotSelectionEnabled(bCanSelectSlots);
 if (PreviewLoadout.IsSet()) ViewModel->SetPreviewLoadout(PreviewLoadout.GetValue());
 Super::NativeConstruct();
 if(!EmptyDetailModel) EmptyDetailModel=NewObject<UASModuleEntryViewModel>(this);
 EmptyDetailModel->SetModule(FASModuleInstanceData(),false,false,false);
 ASItemViewBinding::Set(this, TEXT("ModuleLoadoutVM"), ViewModel);
 ViewModel->RemoveAllFieldValueChangedDelegates(this);
 ViewModel->AddFieldValueChangedDelegate(UASModuleLoadoutViewModel::FFieldNotificationClassDescriptor::Presentation,
  INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,[this](UObject*,UE::FieldNotification::FFieldId){ Refresh(); }));
 Refresh();
}
void UASModuleLoadoutWidget::NativeDestruct()
{
 if (ViewModel) { ViewModel->RemoveAllFieldValueChangedDelegates(this); ViewModel->OnSlotSelected.Unbind(); ViewModel->Shutdown(); }
 Super::NativeDestruct();
}
void UASModuleLoadoutWidget::ShowLobbyLoadout(const TArray<FASModuleInstanceData>& Instances)
{
 if (PreviewLoadout.IsSet() && PreviewLoadout.GetValue()==Instances) return;
 PreviewLoadout = Instances;
 if (ViewModel) ViewModel->SetPreviewLoadout(Instances);
 Refresh();
}
void UASModuleLoadoutWidget::ShowAppliedLoadout()
{
 if (!PreviewLoadout.IsSet()) return;
 PreviewLoadout.Reset();
 if (ViewModel) ViewModel->ClearPreviewLoadout();
 Refresh();
}
void UASModuleLoadoutWidget::SetSidebarLayout(bool bEnabled, int32 InSlot)
{
 bSidebarLayout=bEnabled;
 if(DetailsPanel) DetailsPanel->SetVisibility(bSidebarLayout?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
 if (HighlightedSlot==InSlot) return;
 HighlightedSlot=InSlot; if(ViewModel)ViewModel->SetHighlightedSlot(InSlot);
}
void UASModuleLoadoutWidget::SetSlotSelectionEnabled(bool bEnabled)
{
 if (bCanSelectSlots==bEnabled) return;
 bCanSelectSlots=bEnabled; if(ViewModel)ViewModel->SetSlotSelectionEnabled(bEnabled);
}
void UASModuleLoadoutWidget::Refresh()
{
 if(!SlotsPanel || !ViewModel)return;
 const auto& Models=ViewModel->EntryModels;
 if(EntryWidgets.Num()!=Models.Num())
 {
  const auto Class=EntryWidgetClass.LoadSynchronous();if(!Class)return;
  SlotsPanel->ClearChildren();EntryWidgets.Reset();
  for(int32 Index=0;Index<Models.Num();++Index)
  {
   auto* Widget=CreateWidget<UASModuleEntryWidget>(GetOwningPlayer(),Class);
   Widget->SetViewModel(Models[Index]);EntryWidgets.Add(Widget);
   if(auto* StackSlot=Cast<UStackBoxSlot>(SlotsPanel->AddChild(Widget)))
   {
    StackSlot->SetHorizontalAlignment(HAlign_Left);StackSlot->SetVerticalAlignment(VAlign_Top);
    StackSlot->SetPadding(FMargin(0,0,12,12));
   }
  }
 }
 else for(int32 Index=0;Index<Models.Num();++Index)EntryWidgets[Index]->SetViewModel(Models[Index]);
 ASItemViewBinding::Set(this,TEXT("SelectedModuleVM"),Models.IsValidIndex(DetailSlot)?Models[DetailSlot].Get():EmptyDetailModel.Get());
 if(DetailsPanel) DetailsPanel->SetVisibility(bSidebarLayout?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
}
