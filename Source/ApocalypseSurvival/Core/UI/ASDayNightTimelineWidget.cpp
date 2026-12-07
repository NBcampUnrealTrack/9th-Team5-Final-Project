#include "Core/UI/ASDayNightTimelineWidget.h"

#include "Animation/WidgetAnimation.h"
#include "Components/Border.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Widget.h"

void UASDayNightTimelineWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// Designer 미리보기에는 GameState가 없어 숨김 상태가 되므로, 작성된 모습을 그대로 둔다.
	if (IsDesignTime()) return;
	if (!ViewModel) ViewModel = NewObject<UASDayNightTimelineViewModel>(this);

	ViewModel->RemoveAllFieldValueChangedDelegates(this);
	const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RefreshView(); });
	using FFields = UASDayNightTimelineViewModel::FFieldNotificationClassDescriptor;
	ViewModel->AddFieldValueChangedDelegate(FFields::DisplayState, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::DayText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::PhaseText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::TimeText, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::DaySegmentRatio, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::WarningSegmentRatio, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::NightSegmentRatio, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::ElapsedRatio, Changed);
	ViewModel->AddFieldValueChangedDelegate(FFields::bBossNight, Changed);

	ViewModel->Initialize(this, WarningLeadSeconds, RefreshIntervalSeconds);
	RefreshView();
}

void UASDayNightTimelineWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->Deinitialize();
	}
	Super::NativeDestruct();
}

void UASDayNightTimelineWidget::RefreshView()
{
	if (!ViewModel) return;
	const EASDayNightDisplayState State = ViewModel->GetDisplayState();
	if (State == EASDayNightDisplayState::Hidden)
	{
		UpdateWarningPulse(false);
		SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	SetVisibility(ESlateVisibility::HitTestInvisible);

	const FASDayNightTimelineStyle& Style = GetStyleFor(State);
	if (DayText) DayText->SetText(ViewModel->GetDayText());
	if (PhaseText)
	{
		PhaseText->SetText(ViewModel->GetPhaseText());
		PhaseText->SetColorAndOpacity(Style.PhaseColor);
	}
	if (TimeText)
	{
		TimeText->SetText(ViewModel->GetTimeText());
		TimeText->SetColorAndOpacity(Style.TimeColor);
	}
	if (PanelBorder && Style.PanelBrush.DrawAs != ESlateBrushDrawType::NoDrawType)
	{
		PanelBorder->SetBrush(Style.PanelBrush);
	}
	ApplyBrushIfSet(StartIcon, Style.StartIconBrush);
	ApplyBrushIfSet(EndIcon, Style.EndIconBrush);

	SetFillRatio(DaySegment, ViewModel->GetDaySegmentRatio());
	SetFillRatio(WarningSegment, ViewModel->GetWarningSegmentRatio());
	SetFillRatio(NightSegment, ViewModel->GetNightSegmentRatio());
	if (NightSegment)
	{
		NightSegment->SetColorAndOpacity(ViewModel->GetIsBossNight() ? BossNightSegmentColor : NightSegmentColor);
	}
	const float Elapsed = ViewModel->GetElapsedRatio();
	SetFillRatio(ElapsedMask, Elapsed);
	SetFillRatio(RemainingSpacer, 1.f - Elapsed);

	UpdateWarningPulse(State == EASDayNightDisplayState::NightWarning);
}

const FASDayNightTimelineStyle& UASDayNightTimelineWidget::GetStyleFor(EASDayNightDisplayState State) const
{
	switch (State)
	{
	case EASDayNightDisplayState::NightWarning: return WarningStyle;
	case EASDayNightDisplayState::Night: return NightStyle;
	case EASDayNightDisplayState::BossNight: return BossNightStyle;
	default: return DayStyle;
	}
}

void UASDayNightTimelineWidget::SetFillRatio(UWidget* Widget, float Ratio)
{
	UHorizontalBoxSlot* BoxSlot = Widget ? Cast<UHorizontalBoxSlot>(Widget->Slot) : nullptr;
	if (!BoxSlot) return;
	FSlateChildSize Size(ESlateSizeRule::Fill);
	Size.Value = FMath::Clamp(Ratio, 0.f, 1.f);
	BoxSlot->SetSize(Size);
}

void UASDayNightTimelineWidget::ApplyBrushIfSet(UImage* Image, const FSlateBrush& Brush)
{
	if (Image && Brush.DrawAs != ESlateBrushDrawType::NoDrawType) Image->SetBrush(Brush);
}

void UASDayNightTimelineWidget::UpdateWarningPulse(bool bWarning)
{
	if (!WarningPulse) return;
	const bool bPlaying = IsAnimationPlaying(WarningPulse);
	if (bWarning && !bPlaying)
	{
		PlayAnimation(WarningPulse, 0.f, 0);
	}
	else if (!bWarning && bPlaying)
	{
		StopAnimation(WarningPulse);
	}
}
