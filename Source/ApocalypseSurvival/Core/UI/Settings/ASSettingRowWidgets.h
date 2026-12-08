#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateTypes.h"
#include "Types/SlateEnums.h"
#include "ASSettingRowWidgets.generated.h"

class UBorder;
class UButton;
class UCheckBox;
class UComboBoxString;
class UImage;
class UPanelWidget;
class UProgressBar;
class USlider;
class UTextBlock;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FRowFocusedEvent, UASSettingRowWidget*);
	FRowFocusedEvent OnRowFocused;
	FSimpleMulticastDelegate OnResetRequested;

	void SetDescription(FText InDescription);
	void ResetDescription();
	void SetChangedMarkerVisible(bool bVisible);
	void SetRowEnabled(bool bEnabled);
	void SetResetEnabled(bool bEnabled);
	bool HasResetButton() const { return ResetButton != nullptr; }
	const FText& GetRowLabel() const { return Label; }
	const FText& GetRowDescription() const { return DescriptionOverride.Get(Description); }

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& FocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& FocusEvent) override;

	UPROPERTY(EditAnywhere, Category = "Settings Row")
	FText Label;
	UPROPERTY(EditAnywhere, Category = "Settings Row")
	FText Description;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DescriptionText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> ChangedMarker;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> RowBackground;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResetButton;

	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FLinearColor NormalColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FLinearColor HoverColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row", meta = (ClampMin = "0", ClampMax = "1"))
	float ResetDisabledOpacity = 1.0f;

private:
	UFUNCTION()
	void HandleResetClicked();
	void RefreshDescription();
	void RefreshInteractionVisuals();
	TOptional<FText> DescriptionOverride;
	bool bChangedMarkerVisible = false;
	bool bPointerOverRow = false;
	bool bContainsFocus = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingChoiceRow : public UASSettingRowWidget
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FSelectionChangedEvent, int32);
	FSelectionChangedEvent OnSelectionChanged;

	virtual void SetOptions(const TArray<FText>& Options) PURE_VIRTUAL(UASSettingChoiceRow::SetOptions, );
	virtual void SetSelectedIndex(int32 Index) PURE_VIRTUAL(UASSettingChoiceRow::SetSelectedIndex, );
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingSelectorRow : public UASSettingChoiceRow
{
	GENERATED_BODY()

public:
	UASSettingSelectorRow(const FObjectInitializer& ObjectInitializer);

	DECLARE_MULTICAST_DELEGATE_OneParam(FStepFromCustomEvent, int32);
	FStepFromCustomEvent OnStepFromCustom;

	virtual void SetOptions(const TArray<FText>& InOptions) override;
	virtual void SetSelectedIndex(int32 Index) override;

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UButton> PrevButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UButton> NextButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UTextBlock> ValueText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> StepContainer;

	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector")
	FSlateBrush StepBrush;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector")
	FVector2D StepSize = FVector2D::ZeroVector;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector", meta = (ClampMin = "0"))
	float StepSpacing = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector")
	FLinearColor StepActiveColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector")
	FLinearColor StepInactiveColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector", meta = (ClampMin = "0", ClampMax = "1"))
	float ArrowEnabledOpacity = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector", meta = (ClampMin = "0", ClampMax = "1"))
	float ArrowDisabledOpacity = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Selector")
	FText CustomText;

private:
	UFUNCTION()
	void HandlePrevClicked();
	UFUNCTION()
	void HandleNextClicked();
	void Step(int32 Direction);
	void RebuildStepIndicators();
	void RefreshSelection();

	TArray<FText> Options;
	int32 SelectedIndex = INDEX_NONE;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingSliderRow : public UASSettingRowWidget
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FSliderValueEvent, float);
	FSliderValueEvent OnValueChanged;
	FSliderValueEvent OnValueCommitted;

	void SetRange(float Min, float Max, float Step);
	void SetValue(float Value, const FText& Display);

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<USlider> Slider;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ValueText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UProgressBar> FillBar;

private:
	UFUNCTION()
	void HandleValueChanged(float Value);
	UFUNCTION()
	void HandleMouseCaptureBegin();
	UFUNCTION()
	void HandleMouseCaptureEnd();
	UFUNCTION()
	void HandleControllerCaptureBegin();
	UFUNCTION()
	void HandleControllerCaptureEnd();
	void CommitCapturedValue();
	void RefreshFillBar(float Value);

	bool bUpdatingValue = false;
	bool bMouseCaptured = false;
	bool bControllerCaptured = false;
	bool bCaptureValueChanged = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingToggleRow : public UASSettingRowWidget
{
	GENERATED_BODY()

public:
	UASSettingToggleRow();

	DECLARE_MULTICAST_DELEGATE_OneParam(FToggledEvent, bool);
	FToggledEvent OnToggled;

	void SetIsOn(bool bIsOn);

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> Toggle;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StateText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UBorder> SwitchTrack;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> SwitchKnob;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UButton> OffButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UButton> OnButton;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> OffLabelText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> OnLabelText;

	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FText OnText;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FText OffText;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Switch")
	FLinearColor TrackOnColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Switch")
	FLinearColor TrackOffColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Switch")
	FLinearColor KnobOnColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Switch")
	FLinearColor KnobOffColor = FLinearColor::White;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Buttons")
	FButtonStyle NormalStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Buttons")
	FButtonStyle SelectedStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Buttons")
	FSlateColor NormalTextColor = FSlateColor::UseForeground();
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row|Buttons")
	FSlateColor SelectedTextColor = FSlateColor::UseForeground();

private:
	UFUNCTION()
	void HandleToggled(bool bIsOn);
	UFUNCTION()
	void HandleOffClicked();
	UFUNCTION()
	void HandleOnClicked();
	void RefreshToggleVisuals(bool bIsOn);
	bool bUpdatingValue = false;
	bool bCurrentOn = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingDropdownRow : public UASSettingChoiceRow
{
	GENERATED_BODY()

public:
	virtual void SetOptions(const TArray<FText>& Options) override;
	virtual void SetSelectedIndex(int32 Index) override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UComboBoxString> ComboBox;

private:
	UFUNCTION()
	void HandleSelectionChanged(FString SelectedItem, ESelectInfo::Type SelectionType);
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingSegmentButton : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnClicked;

	void SetLabel(FText InLabel);
	void SetSelected(bool bInSelected);

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UButton> Button;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;

	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FButtonStyle NormalStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FButtonStyle SelectedStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FSlateColor NormalTextColor = FSlateColor::UseForeground();
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	FSlateColor SelectedTextColor = FSlateColor::UseForeground();

private:
	UFUNCTION()
	void HandleClicked();
	bool bSelected = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingSegmentedRow : public UASSettingChoiceRow
{
	GENERATED_BODY()

public:
	virtual void SetOptions(const TArray<FText>& Options) override;
	virtual void SetSelectedIndex(int32 Index) override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Row", meta = (BindWidget))
	TObjectPtr<UPanelWidget> ButtonContainer;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Row")
	TSubclassOf<UASSettingSegmentButton> ButtonClass;

private:
	void BindButtons();
	void UnbindButtons();
	void HandleButtonClicked(int32 Index);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UASSettingSegmentButton>> Buttons;
	int32 SelectedIndex = INDEX_NONE;
	bool bConstructed = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingsTabButton : public UUserWidget
{
	GENERATED_BODY()

public:
	DECLARE_MULTICAST_DELEGATE_OneParam(FTabClickedEvent, EASSettingsTab);
	FTabClickedEvent OnTabClicked;

	void SetSelected(bool bInSelected);

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UPROPERTY(EditAnywhere, Category = "Settings Tab")
	EASSettingsTab Tab = EASSettingsTab::Display;
	UPROPERTY(EditAnywhere, Category = "Settings Tab")
	FText Label;

	UPROPERTY(BlueprintReadOnly, Category = "Settings Tab", meta = (BindWidget))
	TObjectPtr<UButton> Button;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Tab", meta = (BindWidget))
	TObjectPtr<UTextBlock> LabelText;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Tab", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> Underline;

	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab")
	FSlateColor NormalTextColor = FSlateColor::UseForeground();
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab")
	FSlateColor SelectedTextColor = FSlateColor::UseForeground();
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab")
	bool bUseCustomLabelFont = false;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab", meta = (EditCondition = "bUseCustomLabelFont"))
	FSlateFontInfo NormalLabelFont;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab", meta = (EditCondition = "bUseCustomLabelFont"))
	FSlateFontInfo SelectedLabelFont;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab")
	bool bUseSelectionStyle = false;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab", meta = (EditCondition = "bUseSelectionStyle"))
	FButtonStyle NormalStyle;
	UPROPERTY(EditDefaultsOnly, Category = "Settings Tab", meta = (EditCondition = "bUseSelectionStyle"))
	FButtonStyle SelectedStyle;

private:
	UFUNCTION()
	void HandleClicked();
	bool bSelected = false;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSettingsSectionHeader : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativePreConstruct() override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings Section")
	FText Title;
	UPROPERTY(BlueprintReadOnly, Category = "Settings Section", meta = (BindWidget))
	TObjectPtr<UTextBlock> TitleText;
};
