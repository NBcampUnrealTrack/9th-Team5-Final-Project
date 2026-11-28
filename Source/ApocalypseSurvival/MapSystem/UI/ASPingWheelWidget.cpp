#include "MapSystem/UI/ASPingWheelWidget.h"

#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/UI/ASPingWheelOptionWidget.h"
#include "MapSystem/UI/ASPingWheelViewModel.h"

void UASPingWheelWidget::SetViewModel(UASPingWheelViewModel* InViewModel)
{
	if (ViewModel == InViewModel)
	{
		return;
	}
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
	}

	ViewModel = InViewModel;
	if (ViewModel)
	{
		using FFields = UASPingWheelViewModel::FFieldNotificationClassDescriptor;
		using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
		ViewModel->AddFieldValueChangedDelegate(FFields::bWheelVisible, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderVisibility(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::SelectedType, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderSelection(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::bJammed, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderSelection(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::GetJammedLabelVisibility, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderJammedLabel(); }));
		ViewModel->AddFieldValueChangedDelegate(FFields::PressScreenPosition, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { UpdateWheelPosition(GetTickSpaceGeometry()); }));
	}
	RenderSelection();
	RenderVisibility();
	RenderJammedLabel();
}

void UASPingWheelWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// 옵션의 PreConstruct에서 적용한 미선택 스타일 위에 현재 선택을 반영한다.
	RenderSelection();
	RenderVisibility();
	RenderJammedLabel();
}

void UASPingWheelWidget::NativeDestruct()
{
	SetViewModel(nullptr);
	Super::NativeDestruct();
}

void UASPingWheelWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	// 뷰포트에 추가한 직후나 크기가 바뀐 프레임의 기하를 반영한다.
	UpdateWheelPosition(MyGeometry);
}

void UASPingWheelWidget::RenderVisibility()
{
	const bool bVisible = ViewModel && ViewModel->IsWheelVisible();
	SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (bVisible)
	{
		UpdateWheelPosition(GetTickSpaceGeometry());
	}
}

void UASPingWheelWidget::RenderSelection()
{
	if (!DangerOption || !OnMyWayOption || !HelpOption || !EnemyOption)
	{
		return;
	}

	const EASPingType SelectedType = ViewModel ? ViewModel->GetSelectedType() : EASPingType::Default;
	const bool bJammed = ViewModel && ViewModel->IsJammed();
	const float OptionOpacity = bJammed ? JammedOptionOpacity : 1.0f;
	const auto RenderOption = [SelectedType, bJammed, OptionOpacity](UASPingWheelOptionWidget* Option, EASPingType Type)
	{
		Option->SetSelected(!bJammed && SelectedType == Type);
		Option->SetRenderOpacity(OptionOpacity);
	};

	RenderOption(DangerOption, EASPingType::Danger);
	RenderOption(OnMyWayOption, EASPingType::OnMyWay);
	RenderOption(HelpOption, EASPingType::Help);
	RenderOption(EnemyOption, EASPingType::Enemy);

	const auto RenderHighlight = [this, SelectedType, bJammed](UImage* Highlight, EASPingType Type)
	{
		if (!Highlight)
		{
			return;
		}

		const bool bSelected = !bJammed && SelectedType == Type;
		if (bSelected)
		{
			FLinearColor TypeColor = UASPingSubsystem::GetTypeColor(Type);
			TypeColor.A = HighlightOpacity;
			Highlight->SetColorAndOpacity(TypeColor);
		}
		Highlight->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	};

	RenderHighlight(DangerHighlight, EASPingType::Danger);
	RenderHighlight(OnMyWayHighlight, EASPingType::OnMyWay);
	RenderHighlight(HelpHighlight, EASPingType::Help);
	RenderHighlight(EnemyHighlight, EASPingType::Enemy);

	if (CancelMark)
	{
		CancelMark->SetVisibility(SelectedType == EASPingType::Default
			? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UASPingWheelWidget::RenderJammedLabel()
{
	if (JammedLabel)
	{
		JammedLabel->SetVisibility(ViewModel ? ViewModel->GetJammedLabelVisibility() : ESlateVisibility::Collapsed);
	}
}

void UASPingWheelWidget::UpdateWheelPosition(const FGeometry& Geometry)
{
	if (!ViewModel || !ViewModel->IsWheelVisible() || !WheelRoot)
	{
		return;
	}

	UCanvasPanelSlot* WheelSlot = Cast<UCanvasPanelSlot>(WheelRoot->Slot);
	const FVector2D LocalSize(Geometry.GetLocalSize());
	const FVector2D WheelSize = WheelRoot->GetDesiredSize();
	if (!WheelSlot || LocalSize.X <= 0.0 || LocalSize.Y <= 0.0 || WheelSize.X <= 0.0 || WheelSize.Y <= 0.0)
	{
		return;
	}

	// 휠이 화면보다 큰 축은 축소 없이 가운데에 배치한다.
	const FVector2D HalfWheel = WheelSize.ComponentMin(LocalSize) * 0.5;
	const FVector2D PressLocal(Geometry.AbsoluteToLocal(ViewModel->GetPressScreenPosition()));
	const FVector2D Position{FVector2f(PressLocal.ComponentMax(HalfWheel).ComponentMin(LocalSize - HalfWheel))};
	if (WheelSlot->GetPosition() != Position)
	{
		WheelSlot->SetPosition(Position);
	}
	ViewModel->SetWheelCenterScreenPosition(FVector2D(Geometry.LocalToAbsolute(Position)));
}
