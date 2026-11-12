#include "Modules/UI/ASModuleEntryWidget.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Components/Button.h"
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
