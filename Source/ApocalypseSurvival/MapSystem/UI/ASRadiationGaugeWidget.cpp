#include "MapSystem/UI/ASRadiationGaugeWidget.h"

#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "MapSystem/UI/ASRadiationGaugeViewModel.h"

#define LOCTEXT_NAMESPACE "ASRadiationGaugeWidget"

UASRadiationGaugeWidget::UASRadiationGaugeWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LabelText = LOCTEXT("Label", "방사능");
	HighLabelText = LOCTEXT("HighLabel", "방사능 높음");
	WarningLabelText = LOCTEXT("WarningLabel", "곧 피폭");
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
	ViewModel->AddFieldValueChangedDelegate(FFields::GetExposurePercent, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderExposureDivider(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::GetGaugeState, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderStyle(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::GetGaugeVisibility, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderVisibility(); }));

	RenderValue();
	RenderExposureDivider();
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

void UASRadiationGaugeWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	const UWorld* World = GetWorld();
	if (Gauge && ViewModel && ViewModel->GetGaugeState() == EASRadiationGaugeState::Damaging && World)
	{
		const double Phase = World->GetRealTimeSeconds() * UE_DOUBLE_TWO_PI * DamagingPulseHz;
		const float Pulse = static_cast<float>(0.5 + 0.5 * FMath::Sin(Phase));
		FLinearColor FillColor = DamagingFillColor;
		FillColor.A = DamagingFillColor.A * FMath::Lerp(DamagingPulseMinAlpha, 1.0f, Pulse);
		Gauge->SetFillColorAndOpacity(FillColor);
	}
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
		ValueText->SetText(FText::AsNumber(Value));
	}
}

void UASRadiationGaugeWidget::RenderExposureDivider()
{
	UHorizontalBoxSlot* SafeSlot = SafeBackground ? Cast<UHorizontalBoxSlot>(SafeBackground->Slot) : nullptr;
	UHorizontalBoxSlot* ExposureSlot = ExposureBackground ? Cast<UHorizontalBoxSlot>(ExposureBackground->Slot) : nullptr;
	if (!SafeSlot || !ExposureSlot)
	{
		return;
	}

	FSlateChildSize Size(ESlateSizeRule::Fill);
	Size.Value = ViewModel->GetExposurePercent();
	SafeSlot->SetSize(Size);
	Size.Value = 1.0f - Size.Value;
	ExposureSlot->SetSize(Size);
}

void UASRadiationGaugeWidget::RenderStyle()
{
	FLinearColor FillColor = NormalFillColor;
	const FText* StateLabel = &LabelText;
	const EASRadiationGaugeState State = ViewModel ? ViewModel->GetGaugeState() : EASRadiationGaugeState::Normal;
	switch (State)
	{
	case EASRadiationGaugeState::High:
		FillColor = HighFillColor;
		StateLabel = &HighLabelText;
		break;
	case EASRadiationGaugeState::Warning:
		FillColor = WarningFillColor;
		StateLabel = &WarningLabelText;
		break;
	case EASRadiationGaugeState::Damaging:
		FillColor = DamagingFillColor;
		StateLabel = &DamagingLabelText;
		break;
	case EASRadiationGaugeState::Normal:
		break;
	}

	if (Gauge)
	{
		Gauge->SetFillColorAndOpacity(FillColor);
	}
	if (Label)
	{
		Label->SetText(*StateLabel);
	}
}

void UASRadiationGaugeWidget::RenderVisibility()
{
	const bool bShow = IsDesignTime() || (ViewModel && ViewModel->GetGaugeVisibility() == ESlateVisibility::Visible);
	SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

#undef LOCTEXT_NAMESPACE
