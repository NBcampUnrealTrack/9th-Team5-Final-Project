#include "Core/UI/ASBossHealthBarWidget.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Core/UI/ASStatusEffectIconListWidget.h"
#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"

void UASBossHealthBarWidget::SetViewModel(UASBossHealthBarViewModel* InViewModel)
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	ViewModel = InViewModel;
	if (ViewModel)
	{
		ViewModel->SetDamageTrailTiming(DamageTrailHoldSeconds, DamageTrailCatchUpSeconds);
		const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RefreshView(); });
		using FFields = UASBossHealthBarViewModel::FFieldNotificationClassDescriptor;
		ViewModel->AddFieldValueChangedDelegate(FFields::BossName, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::DamageTrailFill, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::HealthFill, Changed);
	}
	RefreshView();
}

void UASBossHealthBarWidget::SetStatusEffectViewModel(UASStatusEffectListViewModel* InViewModel)
{
	if (StatusEffectIcons) StatusEffectIcons->SetViewModel(InViewModel);
}

void UASBossHealthBarWidget::SetIntroInputCapture(bool bCapture)
{
	bCaptureIntroInput = bCapture;
	SetIsFocusable(bCapture);
	SetVisibility(bCapture ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
}

void UASBossHealthBarWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIntroInputCapture(bCaptureIntroInput);
	SetViewModel(ViewModel);
}

void UASBossHealthBarWidget::NativeDestruct()
{
	if (ViewModel) ViewModel->RemoveAllFieldValueChangedDelegates(this);
	Super::NativeDestruct();
}

FReply UASBossHealthBarWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	return bCaptureIntroInput ? FReply::Handled() : Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

FReply UASBossHealthBarWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	return bCaptureIntroInput ? FReply::Handled() : Super::NativeOnKeyUp(InGeometry, InKeyEvent);
}

FReply UASBossHealthBarWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return bCaptureIntroInput ? FReply::Handled() : Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UASBossHealthBarWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	return bCaptureIntroInput ? FReply::Handled() : Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent);
}

void UASBossHealthBarWidget::RefreshView()
{
	if (BossNameText) BossNameText->SetText(ViewModel ? ViewModel->GetBossName() : FText::GetEmpty());
	if (DamageTrailBar) DamageTrailBar->SetPercent(ViewModel ? ViewModel->GetDamageTrailFill() : 0.0f);
	if (HealthFillBar) HealthFillBar->SetPercent(ViewModel ? ViewModel->GetHealthFill() : 0.0f);
}
