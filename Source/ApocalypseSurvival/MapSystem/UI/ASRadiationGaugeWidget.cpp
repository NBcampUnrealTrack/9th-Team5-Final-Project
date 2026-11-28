#include "MapSystem/UI/ASRadiationGaugeWidget.h"

#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/UI/ASRadiationGaugeViewModel.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"

#define LOCTEXT_NAMESPACE "ASRadiationGaugeWidget"

UASRadiationGaugeWidget::UASRadiationGaugeWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LabelText = LOCTEXT("Label", "방사능");
	DamagingLabelText = LOCTEXT("DamagingLabel", "방사능 피폭");
}

void UASRadiationGaugeWidget::NativeConstruct()
{
	Super::NativeConstruct();
	TryBindViewModel();
	if (!ViewModel)
	{
		RenderValue();
		RenderStyle();
		RenderVisibility();
	}
}

void UASRadiationGaugeWidget::TryBindViewModel()
{
	if (ViewModel || IsDesignTime())
	{
		return;
	}

	const UASMapViewModelSubsystem* Subsystem = UASMapViewModelSubsystem::Get(this);
	ViewModel = Subsystem ? Subsystem->GetRadiationGaugeViewModel() : nullptr;
	if (!ViewModel)
	{
		return;
	}

	using FFields = UASRadiationGaugeViewModel::FFieldNotificationClassDescriptor;
	using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
	ViewModel->AddFieldValueChangedDelegate(FFields::Radiation, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderValue(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::bDamaging, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderStyle(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::GetGaugeVisibility, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderVisibility(); }));

	RenderValue();
	RenderStyle();
	RenderVisibility();
}

void UASRadiationGaugeWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel = nullptr;
	}
	Super::NativeDestruct();
}

void UASRadiationGaugeWidget::RenderValue()
{
	if (Gauge)
	{
		Gauge->SetPercent(ViewModel ? ViewModel->GetRadiationPercent() : 0.0f);
	}
	if (ValueText)
	{
		const int32 Value = ViewModel ? FMath::RoundToInt(ViewModel->GetRadiation()) : 0;
		ValueText->SetText(FText::Format(LOCTEXT("Value", "{0} / {1}"),
			FText::AsNumber(Value), FText::AsNumber(static_cast<int32>(UASRadiationAttributeSet::MaxRadiation))));
	}
}

void UASRadiationGaugeWidget::RenderStyle()
{
	const bool bDamaging = ViewModel && ViewModel->IsDamaging();
	if (Gauge)
	{
		Gauge->SetFillColorAndOpacity(bDamaging ? DamagingFillColor : NormalFillColor);
	}
	if (Label)
	{
		Label->SetText(bDamaging ? DamagingLabelText : LabelText);
	}
}

void UASRadiationGaugeWidget::RenderVisibility()
{
	const bool bShow = IsDesignTime() || (ViewModel && ViewModel->GetGaugeVisibility() == ESlateVisibility::Visible);
	SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

#undef LOCTEXT_NAMESPACE
