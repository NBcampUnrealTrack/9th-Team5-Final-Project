#include "Characters/Player/UI/ASOverheadHealthBarWidget.h"

#include "Characters/Player/UI/ViewModels/ASOverheadHealthBarViewModel.h"
#include "Items/UI/ASItemViewBinding.h"

void UASOverheadHealthBarWidget::SetHealthBarViewModel(UASOverheadHealthBarViewModel* InViewModel)
{
	ViewModel = InViewModel;
	ASItemViewBinding::Set(this, TEXT("HealthBarVM"), ViewModel);
}

void UASOverheadHealthBarWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!ViewModel) return;
	ViewModel->AdvanceHealthAnimation(InDeltaTime);
	SetVisibility(ViewModel->GetIsVisible() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
