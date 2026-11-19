#include "Modules/UI/ASModuleEntryWidget.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Components/Button.h"
#include "Modules/UI/ASModuleTooltipWidget.h"
#include "Modules/UI/ASModulePresentation.h"
void UASModuleEntryWidget::SetViewModel(UASModuleEntryViewModel* Model)
{
 ViewModel = Model; ASItemViewBinding::Set(this, TEXT("ModuleEntryVM"), ViewModel);
}
void UASModuleEntryWidget::NativeConstruct()
{
 Super::NativeConstruct();
 if (SelectButton) SelectButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Select);
 ASItemViewBinding::Set(this, TEXT("ModuleEntryVM"), ViewModel);
}
void UASModuleEntryWidget::NativeDestruct()
{
 if (SelectButton) SelectButton->OnClicked.RemoveDynamic(this, &ThisClass::Select);
 Super::NativeDestruct();
}
void UASModuleEntryWidget::Select() { if (ViewModel) ViewModel->Select(); }
void UASModuleEntryWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event)
{
 Super::NativeOnMouseEnter(Geometry, Event);
 if (!ViewModel || !ViewModel->InstanceId.IsValid())
 {
  SetToolTip(nullptr); SetToolTipText(FText::GetEmpty());
  if (auto* Root = GetRootWidget()) { Root->SetToolTip(nullptr); Root->SetToolTipText(FText::GetEmpty()); }
  return;
 }
 const auto& Source = ViewModel->Presentation;
 FASModulePresentation Details;
 Details.Name = Source.Name; Details.Category = Source.Category;
 Details.Description = Source.Description; Details.Effects = Source.Effects;
 UASModuleTooltipWidget::Attach(this, Details, Source.Icon);
}
