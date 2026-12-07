#include "Core/UI/ASBossHealthBarWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Core/UI/ASStatusEffectIconListWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"
#include "Engine/LocalPlayer.h"

namespace
{
	const FName GameHUDName(TEXT("GameHUD"));
	const FName DayNightTimelineName(TEXT("WBP_DayNightTimeline"));
}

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
		ViewModel->AddFieldValueChangedDelegate(FFields::PhaseMarkerFill, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::bShowPhaseMarker, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::GuardBandStart, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::GuardBandEnd, Changed);
		ViewModel->AddFieldValueChangedDelegate(FFields::bShowGuardBand, Changed);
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
	const UPanelWidget* BossBody = BossNameText ? BossNameText->GetParent() : nullptr;
	BossVisualGroup = BossBody ? BossBody->GetParent() : nullptr;
	if (const UWidget* Group = BossVisualGroup.Get()) AuthoredBarTranslation = Group->GetRenderTransform().Translation;
	SetIntroInputCapture(bCaptureIntroInput);
	SetViewModel(ViewModel);
}

void UASBossHealthBarWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UpdateTimelinePlacement(MyGeometry);
	UpdatePhaseMarker();
	UpdateGuardBand();
}

void UASBossHealthBarWidget::NativeDestruct()
{
	if (UWidget* Group = BossVisualGroup.Get()) Group->SetRenderTranslation(AuthoredBarTranslation);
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
	UpdatePhaseMarker();
	UpdateGuardBand();
}

void UASBossHealthBarWidget::UpdateTimelinePlacement(const FGeometry& MyGeometry)
{
	UWidget* Group = BossVisualGroup.Get();
	const UOverlaySlot* BarSlot = Group ? Cast<UOverlaySlot>(Group->Slot) : nullptr;
	const UPanelWidget* BarLayout = Group ? Group->GetParent() : nullptr;
	if (!BarLayout || !BarSlot || BarSlot->GetVerticalAlignment() != VAlign_Top) return;

	FVector2D Translation = AuthoredBarTranslation;
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	const UASUIManagerSubsystem* UI = LocalPlayer ? LocalPlayer->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	const UUserWidget* GameHUD = UI ? UI->GetHUD(GameHUDName) : nullptr;
	UWidget* Timeline = GameHUD && GameHUD->IsVisible() ? GameHUD->GetWidgetFromName(DayNightTimelineName) : nullptr;
	const UCanvasPanelSlot* TimelineSlot = Timeline && Timeline->IsVisible() ? Cast<UCanvasPanelSlot>(Timeline->Slot) : nullptr;
	if (TimelineSlot && TimelineSlot->GetAutoSize() && !TimelineSlot->GetAnchors().IsStretchedVertical()
		&& Timeline->GetParent() == GameHUD->GetRootWidget())
	{
		// The two HUDs share player-screen units, and the timeline canvas slot sizes to its content.
		if (Timeline->GetDesiredSize().Y <= 0.0) Timeline->ForceLayoutPrepass();
		const double TimelineHeight = Timeline->GetDesiredSize().Y;
		if (TimelineHeight > 0.0)
		{
			const double TimelineBottom = MyGeometry.GetLocalSize().Y * TimelineSlot->GetAnchors().Minimum.Y
				+ TimelineSlot->GetPosition().Y + TimelineHeight * (1.0 - TimelineSlot->GetAlignment().Y);
			const FGeometry& SafeGeometry = BarLayout->GetCachedGeometry();
			const bool bSafeGeometryReady = SafeGeometry.GetLocalSize().Y > 0.0
				&& FMath::IsNearlyEqual(SafeGeometry.GetAccumulatedLayoutTransform().GetScale(), MyGeometry.GetAccumulatedLayoutTransform().GetScale());
			const double SafeTop = bSafeGeometryReady ? MyGeometry.AbsoluteToLocal(SafeGeometry.LocalToAbsolute(FVector2f::ZeroVector)).Y : 0.0;
			const double Gap = DayNightTimelineGap ? FMath::Max(0.0, DayNightTimelineGap->GetSize().Y) : 0.0;
			const double BarTop = SafeTop + BarSlot->GetPadding().Top + AuthoredBarTranslation.Y;
			Translation.Y += FMath::Max(0.0, TimelineBottom + Gap - BarTop);
		}
	}

	if (!Group->GetRenderTransform().Translation.Equals(Translation)) Group->SetRenderTranslation(Translation);
}

bool UASBossHealthBarWidget::CalculateGuardBandTransform(float BarWidth, float NaturalWidth, float Start, float End, float& OutTranslationX, float& OutScaleX)
{
	if (BarWidth <= 0.0f || NaturalWidth <= 0.0f || End <= Start) return false;
	OutTranslationX = BarWidth * Start;
	OutScaleX = BarWidth * (End - Start) / NaturalWidth;
	return true;
}

void UASBossHealthBarWidget::UpdateGuardBand()
{
	if (!GuardBand) return;
	if (!ViewModel || !ViewModel->GetShowGuardBand())
	{
		GuardBand->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	GuardBand->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (!HealthFillBar) return;
	const float BarWidth = HealthFillBar->GetCachedGeometry().GetLocalSize().X;
	const float NaturalWidth = GuardBand->GetCachedGeometry().GetLocalSize().X;
	float TranslationX = 0.0f;
	float ScaleX = 0.0f;
	if (!CalculateGuardBandTransform(BarWidth, NaturalWidth, ViewModel->GetGuardBandStart(), ViewModel->GetGuardBandEnd(), TranslationX, ScaleX)) return;
	GuardBand->SetRenderTranslation(FVector2D(TranslationX, 0.0f));
	GuardBand->SetRenderScale(FVector2D(ScaleX, 1.0f));
}

float UASBossHealthBarWidget::CalculatePhaseMarkerX(float BarWidth, float MarkerWidth, float PhaseMarkerFill)
{
	if (BarWidth <= 0.0f) return 0.0f;
	return BarWidth * PhaseMarkerFill - FMath::Max(0.0f, MarkerWidth) * 0.5f;
}

void UASBossHealthBarWidget::UpdatePhaseMarker()
{
	if (!PhaseMarker) return;
	// 페이즈 구간은 체력바 0%부터 전환 체력까지를 덮는다. 현재 체력 채움까지만 덮어서, 등장 연출로 체력바가 차오를 때 함께 자란다.
	const float End = ViewModel ? FMath::Min(ViewModel->GetPhaseMarkerFill(), ViewModel->GetHealthFill()) : 0.0f;
	if (!ViewModel || !ViewModel->GetShowPhaseMarker() || End <= 0.0f)
	{
		PhaseMarker->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	PhaseMarker->SetVisibility(ESlateVisibility::HitTestInvisible);
	if (!HealthFillBar) return;
	const float BarWidth = HealthFillBar->GetCachedGeometry().GetLocalSize().X;
	const float NaturalWidth = PhaseMarker->GetCachedGeometry().GetLocalSize().X;
	float TranslationX = 0.0f;
	float ScaleX = 1.0f;
	if (!CalculateGuardBandTransform(BarWidth, NaturalWidth, 0.0f, End, TranslationX, ScaleX)) return;
	PhaseMarker->SetRenderTranslation(FVector2D(TranslationX, 0.0f));
	PhaseMarker->SetRenderScale(FVector2D(ScaleX, 1.0f));
}
