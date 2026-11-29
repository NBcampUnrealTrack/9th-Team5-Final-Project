#include "Characters/Player/UI/ASOverheadActivityWidget.h"

#include "Characters/Player/UI/ViewModels/ASOverheadActivityViewModel.h"
#include "Components/Image.h"
#include "Items/UI/ASItemViewBinding.h"

void UASOverheadActivityWidget::SetActivityViewModel(UASOverheadActivityViewModel* InViewModel)
{
	ViewModel = InViewModel;
	// WBP의 Manual 컨텍스트 "ViewModel"에 공급한다 (View Bindings가 DisplayedActivity를 읽는다).
	ASItemViewBinding::Set(this, TEXT("ActivityVM"), ViewModel);
}

void UASOverheadActivityWidget::NativeTick(const FGeometry& MyGeometry, const float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (!ViewModel) return;
	ViewModel->AdvanceFade(InDeltaTime);
	if (Image && ViewModel->GetIcon()) Image->SetBrushFromTexture(ViewModel->GetIcon());
	SetRenderOpacity(ViewModel->GetAlpha());
	SetVisibility(ViewModel->GetIsVisible() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
