#include "Modules/UI/ASModuleMenuWidget.h"
#include "Modules/UI/ViewModels/ASModuleMenuViewModel.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ASModuleEntryWidget.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Components/Button.h"
#include "Components/UniformGridPanel.h"
#include "Engine/LocalPlayer.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
UASModuleMenuWidget::UASModuleMenuWidget(const FObjectInitializer& Initializer):Super(Initializer)
{
 SetIsFocusable(true);
 EntryWidgetClass=FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Modules/UI/WBP_ModuleInventoryEntry.WBP_ModuleInventoryEntry_C"));
}
void UASModuleMenuWidget::NativeConstruct()
{
 Super::NativeConstruct();
 if (!ViewModel) ViewModel=NewObject<UASModuleMenuViewModel>(this);
 ViewModel->Initialize(GetOwningPlayer());
 ASItemViewBinding::Set(this,TEXT("ModuleMenuVM"),ViewModel);
 ViewModel->OnChanged.AddUObject(this,&ThisClass::Refresh);
 if (LoadoutWidget) LoadoutWidget->OnSlotSelected.BindUObject(ViewModel,&UASModuleMenuViewModel::SelectSlot);
 if (EquipButton) EquipButton->OnClicked.AddUniqueDynamic(this,&ThisClass::Equip);
 if (UnequipButton) UnequipButton->OnClicked.AddUniqueDynamic(this,&ThisClass::Unequip);
 if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this,&ThisClass::Close);
 Refresh();
}
void UASModuleMenuWidget::NativeDestruct()
{
 if (ViewModel) { ViewModel->OnChanged.RemoveAll(this); ViewModel->Shutdown(); }
 if (LoadoutWidget) LoadoutWidget->OnSlotSelected.Unbind();
 if (EquipButton) EquipButton->OnClicked.RemoveDynamic(this,&ThisClass::Equip);
 if (UnequipButton) UnequipButton->OnClicked.RemoveDynamic(this,&ThisClass::Unequip);
 if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this,&ThisClass::Close);
 Super::NativeDestruct();
}
void UASModuleMenuWidget::NativeTick(const FGeometry& Geometry,float DeltaTime)
{
 Super::NativeTick(Geometry,DeltaTime); if (ViewModel) ViewModel->ObserveSources();
}
void UASModuleMenuWidget::Refresh()
{
 if (!ViewModel) return;
 if (InventoryGrid && (!bInventoryRendered || RenderedEntries!=ViewModel->InventoryEntries))
 {
  const auto Class=EntryWidgetClass.LoadSynchronous();
  if (Class)
  {
   InventoryGrid->ClearChildren(); RenderedEntries=ViewModel->InventoryEntries;
   const int32 Columns=FMath::Max(1,InventoryColumns);
   const int32 Cells=FMath::Max(MinimumInventoryCells,FMath::DivideAndRoundUp(RenderedEntries.Num(),Columns)*Columns);
   for (int32 Index=0;Index<Cells;++Index)
   {
    auto* Entry=CreateWidget<UASModuleEntryWidget>(GetOwningPlayer(),Class);
    Entry->SetViewModel(RenderedEntries.IsValidIndex(Index)?RenderedEntries[Index].Get():NewObject<UASModuleEntryViewModel>(this));
    InventoryGrid->AddChildToUniformGrid(Entry,Index/Columns,Index%Columns);
   }
   bInventoryRendered=true;
  }
 }
 ASItemViewBinding::Set(this,TEXT("SelectedModuleVM"),ViewModel->SelectedEntry);
 if (LoadoutWidget)
 {
  const bool bEditable=ViewModel->IsEditable();
  LoadoutWidget->SetSidebarLayout(true,bEditable?ViewModel->GetSelectedSlot():INDEX_NONE);
  LoadoutWidget->SetSlotSelectionEnabled(bEditable);
  if (bEditable) LoadoutWidget->ShowLobbyLoadout(ViewModel->GetDisplayedLoadout());
  else LoadoutWidget->ShowAppliedLoadout();
 }
}
void UASModuleMenuWidget::SelectModule(FGuid Id) { if(ViewModel) ViewModel->SelectModule(Id); }
FGuid UASModuleMenuWidget::GetSelectedModuleId() const { return ViewModel?ViewModel->GetSelectedModuleId():FGuid(); }
void UASModuleMenuWidget::Equip() { if(ViewModel) ViewModel->ActivateSelection(); }
void UASModuleMenuWidget::Unequip() { if(ViewModel) ViewModel->Unequip(); }
void UASModuleMenuWidget::Close() { if(auto* Local=GetOwningLocalPlayer()) Local->GetSubsystem<UASModuleMenuSubsystem>()->CloseModuleMenu(); }
FReply UASModuleMenuWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event)
{
 if (Event.GetKey()==EKeys::Escape && !Event.IsRepeat()) { Close(); return FReply::Handled(); }
 const auto* Settings = GetOwningLocalPlayer() ? GetOwningLocalPlayer()->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
 const FKey ActionKey = Settings ? Settings->GetMenuShortcutKey(EASMenuShortcut::ActivateModule) : GetDefault<UASFrontendSettings>()->ModuleActionKey;
 if(Event.GetKey()==ActionKey && !Event.IsControlDown() && !Event.IsAltDown() && !Event.IsShiftDown() && !Event.IsCommandDown())
 { if(!Event.IsRepeat()) Equip(); return FReply::Handled(); }
 return Super::NativeOnPreviewKeyDown(Geometry,Event);
}
