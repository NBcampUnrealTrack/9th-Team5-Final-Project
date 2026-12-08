#include "Core/UI/Settings/ASSettingRowWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/ComboBoxString.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"

void UASSettingRowWidget::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (LabelText)
	{
		LabelText->SetText(Label);
	}
	RefreshDescription();
	SetChangedMarkerVisible(bChangedMarkerVisible);
	RefreshInteractionVisuals();
}

void UASSettingRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ResetButton)
	{
		ResetButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleResetClicked);
	}
}

void UASSettingRowWidget::NativeDestruct()
{
	if (ResetButton)
	{
		ResetButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleResetClicked);
	}
	bPointerOverRow = false;
	bContainsFocus = false;
	Super::NativeDestruct();
}

void UASSettingRowWidget::NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseEnter(Geometry, MouseEvent);
	bPointerOverRow = true;
	RefreshInteractionVisuals();
	OnRowFocused.Broadcast(this);
}

void UASSettingRowWidget::NativeOnMouseLeave(const FPointerEvent& MouseEvent)
{
	Super::NativeOnMouseLeave(MouseEvent);
	bPointerOverRow = false;
	RefreshInteractionVisuals();
}

void UASSettingRowWidget::NativeOnAddedToFocusPath(const FFocusEvent& FocusEvent)
{
	Super::NativeOnAddedToFocusPath(FocusEvent);
	bContainsFocus = true;
	RefreshInteractionVisuals();
	OnRowFocused.Broadcast(this);
}

void UASSettingRowWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& FocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(FocusEvent);
	bContainsFocus = false;
	RefreshInteractionVisuals();
}

void UASSettingRowWidget::SetDescription(FText InDescription)
{
	DescriptionOverride = MoveTemp(InDescription);
	RefreshDescription();
}

void UASSettingRowWidget::ResetDescription()
{
	DescriptionOverride.Reset();
	RefreshDescription();
}

void UASSettingRowWidget::RefreshDescription()
{
	if (DescriptionText)
	{
		const FText& Text = GetRowDescription();
		DescriptionText->SetText(Text);
		DescriptionText->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void UASSettingRowWidget::SetChangedMarkerVisible(const bool bVisible)
{
	bChangedMarkerVisible = bVisible;
	if (ChangedMarker)
	{
		ChangedMarker->SetVisibility(bVisible ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void UASSettingRowWidget::SetRowEnabled(const bool bEnabled)
{
	SetIsEnabled(bEnabled);
}

void UASSettingRowWidget::SetResetEnabled(const bool bEnabled)
{
	if (ResetButton)
	{
		ResetButton->SetIsEnabled(bEnabled);
		ResetButton->SetRenderOpacity(bEnabled ? 1.0f : ResetDisabledOpacity);
	}
}

void UASSettingRowWidget::HandleResetClicked()
{
	if (GetIsEnabled() && ResetButton && ResetButton->GetIsEnabled())
	{
		OnResetRequested.Broadcast();
	}
}

void UASSettingRowWidget::RefreshInteractionVisuals()
{
	if (RowBackground)
	{
		RowBackground->SetBrushColor(bPointerOverRow || bContainsFocus ? HoverColor : NormalColor);
	}
}

UASSettingSelectorRow::UASSettingSelectorRow(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, CustomText(NSLOCTEXT("ASSettingsRow", "CustomSelection", "사용자 지정"))
{
	SetIsFocusable(true);
}

void UASSettingSelectorRow::NativePreConstruct()
{
	Super::NativePreConstruct();
	RefreshSelection();
}

void UASSettingSelectorRow::NativeConstruct()
{
	Super::NativeConstruct();
	if (PrevButton)
	{
		PrevButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandlePrevClicked);
	}
	if (NextButton)
	{
		NextButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleNextClicked);
	}
}

void UASSettingSelectorRow::NativeDestruct()
{
	if (PrevButton)
	{
		PrevButton->OnClicked.RemoveDynamic(this, &ThisClass::HandlePrevClicked);
	}
	if (NextButton)
	{
		NextButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleNextClicked);
	}
	Super::NativeDestruct();
}

FReply UASSettingSelectorRow::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	const FKey Key = KeyEvent.GetKey();
	if (GetIsEnabled() && (Key == EKeys::Left || Key == EKeys::Right))
	{
		Step(Key == EKeys::Left ? -1 : 1);
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, KeyEvent);
}

void UASSettingSelectorRow::SetOptions(const TArray<FText>& InOptions)
{
	Options = InOptions;
	RebuildStepIndicators();
	SetSelectedIndex(SelectedIndex);
}

void UASSettingSelectorRow::SetSelectedIndex(const int32 Index)
{
	SelectedIndex = Options.IsValidIndex(Index) ? Index : INDEX_NONE;
	RefreshSelection();
}

void UASSettingSelectorRow::HandlePrevClicked()
{
	Step(-1);
}

void UASSettingSelectorRow::HandleNextClicked()
{
	Step(1);
}

void UASSettingSelectorRow::Step(const int32 Direction)
{
	if (!GetIsEnabled() || Options.IsEmpty())
	{
		return;
	}

	if (SelectedIndex == INDEX_NONE)
	{
		OnStepFromCustom.Broadcast(Direction);
		return;
	}

	const int32 NextIndex = SelectedIndex + Direction;
	if (Options.IsValidIndex(NextIndex))
	{
		SetSelectedIndex(NextIndex);
		OnSelectionChanged.Broadcast(NextIndex);
	}
}

void UASSettingSelectorRow::RebuildStepIndicators()
{
	if (!StepContainer || !WidgetTree)
	{
		return;
	}

	StepContainer->ClearChildren();
	for (int32 Index = 0; Index < Options.Num(); ++Index)
	{
		UImage* StepImage = WidgetTree->ConstructWidget<UImage>();
		StepImage->SetBrush(StepBrush);
		StepImage->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (StepSize.X > 0.0 && StepSize.Y > 0.0)
		{
			StepImage->SetDesiredSizeOverride(StepSize);
		}
		if (UHorizontalBoxSlot* StepSlot = Cast<UHorizontalBoxSlot>(StepContainer->AddChild(StepImage)))
		{
			StepSlot->SetPadding(FMargin(Index == 0 ? 0.0f : StepSpacing, 0.0f, 0.0f, 0.0f));
			StepSlot->SetVerticalAlignment(VAlign_Center);
		}
	}
}

void UASSettingSelectorRow::RefreshSelection()
{
	if (ValueText)
	{
		ValueText->SetText(SelectedIndex == INDEX_NONE ? CustomText : Options[SelectedIndex]);
	}
	if (StepContainer)
	{
		for (int32 Index = 0; Index < StepContainer->GetChildrenCount(); ++Index)
		{
			if (UImage* StepImage = Cast<UImage>(StepContainer->GetChildAt(Index)))
			{
				StepImage->SetColorAndOpacity(Index == SelectedIndex ? StepActiveColor : StepInactiveColor);
			}
		}
	}

	const bool bCanStepFromCustom = SelectedIndex == INDEX_NONE && !Options.IsEmpty();
	const auto ApplyArrowState = [this](UButton* Button, bool bCanStep)
	{
		if (Button)
		{
			Button->SetIsEnabled(bCanStep);
			Button->SetRenderOpacity(bCanStep ? ArrowEnabledOpacity : ArrowDisabledOpacity);
		}
	};
	ApplyArrowState(PrevButton, bCanStepFromCustom || Options.IsValidIndex(SelectedIndex - 1));
	ApplyArrowState(NextButton, bCanStepFromCustom || Options.IsValidIndex(SelectedIndex + 1));
}

void UASSettingSliderRow::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (Slider)
	{
		RefreshFillBar(Slider->GetValue());
	}
}

void UASSettingSliderRow::NativeConstruct()
{
	Super::NativeConstruct();
	if (Slider)
	{
		Slider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleValueChanged);
		Slider->OnMouseCaptureBegin.AddUniqueDynamic(this, &ThisClass::HandleMouseCaptureBegin);
		Slider->OnMouseCaptureEnd.AddUniqueDynamic(this, &ThisClass::HandleMouseCaptureEnd);
		Slider->OnControllerCaptureBegin.AddUniqueDynamic(this, &ThisClass::HandleControllerCaptureBegin);
		Slider->OnControllerCaptureEnd.AddUniqueDynamic(this, &ThisClass::HandleControllerCaptureEnd);
	}
}

void UASSettingSliderRow::NativeDestruct()
{
	if (Slider)
	{
		Slider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleValueChanged);
		Slider->OnMouseCaptureBegin.RemoveDynamic(this, &ThisClass::HandleMouseCaptureBegin);
		Slider->OnMouseCaptureEnd.RemoveDynamic(this, &ThisClass::HandleMouseCaptureEnd);
		Slider->OnControllerCaptureBegin.RemoveDynamic(this, &ThisClass::HandleControllerCaptureBegin);
		Slider->OnControllerCaptureEnd.RemoveDynamic(this, &ThisClass::HandleControllerCaptureEnd);
	}
	bMouseCaptured = false;
	bControllerCaptured = false;
	CommitCapturedValue();
	Super::NativeDestruct();
}

void UASSettingSliderRow::SetRange(const float Min, const float Max, const float Step)
{
	if (Slider)
	{
		const TGuardValue<bool> Updating(bUpdatingValue, true);
		Slider->SetMinValue(Min);
		Slider->SetMaxValue(Max);
		Slider->SetStepSize(Step);
		RefreshFillBar(Slider->GetValue());
	}
}

void UASSettingSliderRow::SetValue(const float Value, const FText& Display)
{
	if (Slider)
	{
		const TGuardValue<bool> Updating(bUpdatingValue, true);
		Slider->SetValue(Value);
		RefreshFillBar(Slider->GetValue());
	}
	if (ValueText)
	{
		ValueText->SetText(Display);
	}
}

FReply UASSettingSliderRow::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	const TSharedPtr<SWidget> SliderWidget = Slider ? Slider->GetCachedWidget() : nullptr;
	if (!SliderWidget || KeyEvent.GetKey().IsGamepadKey() || !Slider->GetIsEnabled()
		|| Slider->IsLocked() || !SliderWidget->HasUserFocus(KeyEvent.GetUserIndex()).IsSet())
	{
		return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
	}

	// Slate can require a capture for directional input. Keyboard adjustments commit each step.
	const EUINavigation Direction = FSlateApplication::Get().GetNavigationDirectionFromKey(KeyEvent);
	const bool bHorizontal = Slider->GetOrientation() == Orient_Horizontal;
	const bool bIncrease = Direction == (bHorizontal ? EUINavigation::Right : EUINavigation::Up);
	const bool bDecrease = Direction == (bHorizontal ? EUINavigation::Left : EUINavigation::Down);
	if (!bIncrease && !bDecrease)
	{
		return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
	}

	const float PreviousValue = Slider->GetValue();
	const float Step = Slider->GetStepSize();
	const float NewValue = FMath::Clamp(PreviousValue + (bIncrease ? Step : -Step), Slider->GetMinValue(), Slider->GetMaxValue());
	if (NewValue != PreviousValue)
	{
		{
			const TGuardValue<bool> Updating(bUpdatingValue, true);
			Slider->SetValue(NewValue);
		}
		bCaptureValueChanged = false;
		RefreshFillBar(NewValue);
		OnValueChanged.Broadcast(NewValue);
		OnValueCommitted.Broadcast(NewValue);
	}
	return FReply::Handled();
}

void UASSettingSliderRow::HandleValueChanged(const float Value)
{
	if (bUpdatingValue)
	{
		return;
	}

	const bool bCaptured = bMouseCaptured || bControllerCaptured;
	bCaptureValueChanged = bCaptured;
	RefreshFillBar(Value);
	OnValueChanged.Broadcast(Value);
	if (!bCaptured)
	{
		OnValueCommitted.Broadcast(Value);
	}
}

void UASSettingSliderRow::HandleMouseCaptureBegin()
{
	bMouseCaptured = true;
}

void UASSettingSliderRow::HandleMouseCaptureEnd()
{
	bMouseCaptured = false;
	CommitCapturedValue();
}

void UASSettingSliderRow::HandleControllerCaptureBegin()
{
	bControllerCaptured = true;
}

void UASSettingSliderRow::HandleControllerCaptureEnd()
{
	bControllerCaptured = false;
	CommitCapturedValue();
}

void UASSettingSliderRow::CommitCapturedValue()
{
	if (Slider && bCaptureValueChanged && !bMouseCaptured && !bControllerCaptured)
	{
		bCaptureValueChanged = false;
		OnValueCommitted.Broadcast(Slider->GetValue());
	}
}

void UASSettingSliderRow::RefreshFillBar(const float Value)
{
	if (!FillBar || !Slider)
	{
		return;
	}
	const float Min = Slider->GetMinValue();
	const float Range = Slider->GetMaxValue() - Min;
	FillBar->SetPercent(Range > 0.0f ? FMath::Clamp((Value - Min) / Range, 0.0f, 1.0f) : 0.0f);
}

UASSettingToggleRow::UASSettingToggleRow()
	: OnText(NSLOCTEXT("ASSettingsRow", "ToggleOn", "켬"))
	, OffText(NSLOCTEXT("ASSettingsRow", "ToggleOff", "끔"))
{
}

void UASSettingToggleRow::NativePreConstruct()
{
	Super::NativePreConstruct();
	bCurrentOn = Toggle ? Toggle->IsChecked() : bCurrentOn;
	RefreshToggleVisuals(bCurrentOn);
}

void UASSettingToggleRow::NativeConstruct()
{
	Super::NativeConstruct();
	if (Toggle)
	{
		Toggle->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleToggled);
	}
	if (OffButton)
	{
		OffButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleOffClicked);
	}
	if (OnButton)
	{
		OnButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleOnClicked);
	}
}

void UASSettingToggleRow::NativeDestruct()
{
	if (Toggle)
	{
		Toggle->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleToggled);
	}
	if (OffButton)
	{
		OffButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleOffClicked);
	}
	if (OnButton)
	{
		OnButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleOnClicked);
	}
	Super::NativeDestruct();
}

void UASSettingToggleRow::SetIsOn(const bool bIsOn)
{
	bCurrentOn = bIsOn;
	if (Toggle)
	{
		const TGuardValue<bool> Updating(bUpdatingValue, true);
		Toggle->SetIsChecked(bIsOn);
	}
	RefreshToggleVisuals(bIsOn);
}

void UASSettingToggleRow::HandleToggled(const bool bIsOn)
{
	if (!bUpdatingValue && bCurrentOn != bIsOn)
	{
		SetIsOn(bIsOn);
		OnToggled.Broadcast(bIsOn);
	}
}

void UASSettingToggleRow::HandleOffClicked()
{
	HandleToggled(false);
}

void UASSettingToggleRow::HandleOnClicked()
{
	HandleToggled(true);
}

void UASSettingToggleRow::RefreshToggleVisuals(const bool bIsOn)
{
	if (StateText)
	{
		StateText->SetText(bIsOn ? OnText : OffText);
	}
	if (SwitchTrack)
	{
		SwitchTrack->SetBrushColor(bIsOn ? TrackOnColor : TrackOffColor);
		if (SwitchKnob && SwitchTrack->GetContent() == SwitchKnob.Get())
		{
			SwitchTrack->SetHorizontalAlignment(bIsOn ? HAlign_Right : HAlign_Left);
		}
	}
	if (UImage* KnobImage = Cast<UImage>(SwitchKnob.Get()))
	{
		KnobImage->SetColorAndOpacity(bIsOn ? KnobOnColor : KnobOffColor);
	}
	const auto ApplyButtonStyle = [this](UButton* Button, UTextBlock* LabelWidget, bool bSelected, const FText& ButtonText)
	{
		if (Button)
		{
			Button->SetStyle(bSelected ? SelectedStyle : NormalStyle);
		}
		if (LabelWidget)
		{
			LabelWidget->SetText(ButtonText);
			LabelWidget->SetColorAndOpacity(bSelected ? SelectedTextColor : NormalTextColor);
		}
	};
	ApplyButtonStyle(OffButton, OffLabelText, !bIsOn, OffText);
	ApplyButtonStyle(OnButton, OnLabelText, bIsOn, OnText);
}

void UASSettingDropdownRow::NativeConstruct()
{
	Super::NativeConstruct();
	if (ComboBox)
	{
		ComboBox->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleSelectionChanged);
	}
}

void UASSettingDropdownRow::NativeDestruct()
{
	if (ComboBox)
	{
		ComboBox->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleSelectionChanged);
	}
	Super::NativeDestruct();
}

void UASSettingDropdownRow::SetOptions(const TArray<FText>& Options)
{
	if (!ComboBox)
	{
		return;
	}

	ComboBox->ClearOptions();
	for (const FText& Option : Options)
	{
		ComboBox->AddOption(Option.ToString());
	}
}

void UASSettingDropdownRow::SetSelectedIndex(const int32 Index)
{
	if (!ComboBox || ComboBox->GetSelectedIndex() == Index)
	{
		return;
	}

	if (Index >= 0 && Index < ComboBox->GetOptionCount())
	{
		ComboBox->SetSelectedIndex(Index);
	}
	else
	{
		ComboBox->ClearSelection();
	}
}

void UASSettingDropdownRow::HandleSelectionChanged(FString, const ESelectInfo::Type SelectionType)
{
	if (ComboBox && SelectionType != ESelectInfo::Direct)
	{
		const int32 Index = ComboBox->GetSelectedIndex();
		if (Index != INDEX_NONE)
		{
			OnSelectionChanged.Broadcast(Index);
		}
	}
}

void UASSettingSegmentButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	SetSelected(bSelected);
}

void UASSettingSegmentButton::NativeConstruct()
{
	Super::NativeConstruct();
	if (Button)
	{
		Button->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleClicked);
	}
}

void UASSettingSegmentButton::NativeDestruct()
{
	if (Button)
	{
		Button->OnClicked.RemoveDynamic(this, &ThisClass::HandleClicked);
	}
	Super::NativeDestruct();
}

void UASSettingSegmentButton::SetLabel(FText InLabel)
{
	if (LabelText)
	{
		LabelText->SetText(MoveTemp(InLabel));
	}
}

void UASSettingSegmentButton::SetSelected(const bool bInSelected)
{
	bSelected = bInSelected;
	if (Button)
	{
		Button->SetStyle(bSelected ? SelectedStyle : NormalStyle);
	}
	if (LabelText)
	{
		LabelText->SetColorAndOpacity(bSelected ? SelectedTextColor : NormalTextColor);
	}
}

void UASSettingSegmentButton::HandleClicked()
{
	OnClicked.Broadcast();
}

void UASSettingSegmentedRow::NativeConstruct()
{
	Super::NativeConstruct();
	bConstructed = true;
	BindButtons();
}

void UASSettingSegmentedRow::NativeDestruct()
{
	bConstructed = false;
	UnbindButtons();
	Super::NativeDestruct();
}

void UASSettingSegmentedRow::SetOptions(const TArray<FText>& Options)
{
	if (!ButtonContainer)
	{
		return;
	}

	UnbindButtons();
	ButtonContainer->ClearChildren();
	Buttons.Reset();
	SelectedIndex = INDEX_NONE;
	if (!ButtonClass)
	{
		return;
	}

	Buttons.SetNum(Options.Num());
	for (int32 Index = 0; Index < Options.Num(); ++Index)
	{
		UASSettingSegmentButton* Segment = CreateWidget<UASSettingSegmentButton>(this, ButtonClass);
		if (Segment)
		{
			Segment->SetLabel(Options[Index]);
			if (UHorizontalBoxSlot* SegmentSlot = Cast<UHorizontalBoxSlot>(ButtonContainer->AddChild(Segment)))
			{
				SegmentSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			}
			Buttons[Index] = Segment;
		}
	}
	if (bConstructed)
	{
		BindButtons();
	}
}

void UASSettingSegmentedRow::SetSelectedIndex(const int32 Index)
{
	const int32 NextIndex = Buttons.IsValidIndex(Index) && Buttons[Index] ? Index : INDEX_NONE;
	if (NextIndex == SelectedIndex)
	{
		return;
	}

	if (Buttons.IsValidIndex(SelectedIndex))
	{
		Buttons[SelectedIndex]->SetSelected(false);
	}
	SelectedIndex = NextIndex;
	if (Buttons.IsValidIndex(SelectedIndex))
	{
		Buttons[SelectedIndex]->SetSelected(true);
	}
}

void UASSettingSegmentedRow::BindButtons()
{
	for (int32 Index = 0; Index < Buttons.Num(); ++Index)
	{
		if (UASSettingSegmentButton* Segment = Buttons[Index])
		{
			Segment->OnClicked.AddUObject(this, &ThisClass::HandleButtonClicked, Index);
		}
	}
}

void UASSettingSegmentedRow::UnbindButtons()
{
	for (UASSettingSegmentButton* Segment : Buttons)
	{
		if (Segment)
		{
			Segment->OnClicked.RemoveAll(this);
		}
	}
}

void UASSettingSegmentedRow::HandleButtonClicked(const int32 Index)
{
	if (Index != SelectedIndex)
	{
		SetSelectedIndex(Index);
		OnSelectionChanged.Broadcast(Index);
	}
}

void UASSettingsTabButton::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (LabelText)
	{
		LabelText->SetText(Label);
	}
	SetSelected(bSelected);
}

void UASSettingsTabButton::NativeConstruct()
{
	Super::NativeConstruct();
	if (Button)
	{
		Button->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleClicked);
	}
}

void UASSettingsTabButton::NativeDestruct()
{
	if (Button)
	{
		Button->OnClicked.RemoveDynamic(this, &ThisClass::HandleClicked);
	}
	Super::NativeDestruct();
}

void UASSettingsTabButton::SetSelected(const bool bInSelected)
{
	bSelected = bInSelected;
	if (Button && bUseSelectionStyle)
	{
		Button->SetStyle(bSelected ? SelectedStyle : NormalStyle);
	}
	if (Underline)
	{
		Underline->SetVisibility(bSelected ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	}
	if (LabelText)
	{
		LabelText->SetColorAndOpacity(bSelected ? SelectedTextColor : NormalTextColor);
		if (bUseCustomLabelFont) LabelText->SetFont(bSelected ? SelectedLabelFont : NormalLabelFont);
	}
}

void UASSettingsTabButton::HandleClicked()
{
	OnTabClicked.Broadcast(Tab);
}

void UASSettingsSectionHeader::NativePreConstruct()
{
	Super::NativePreConstruct();
	if (TitleText)
	{
		TitleText->SetText(Title);
	}
}
