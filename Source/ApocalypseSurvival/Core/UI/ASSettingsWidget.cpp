#include "Core/UI/ASSettingsWidget.h"

#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Audio/ASAmbientAudioSettings.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASDisplayDefaultsSettings.h"
#include "Core/Settings/ASGraphicsPresetSettings.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASKeyBindingsWidget.h"
#include "Core/UI/Settings/ASSettingRowWidgets.h"
#include "Core/UI/ASVideoModeConfirmationWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/SWindow.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Input/Events.h"
#include "Scalability.h"
#include "Skills/Settings/ASSkillSettingsSaveGame.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"
#include <type_traits>

namespace
{
	using FViewModel = UASSettingsViewModel;
	using FQualityValue = int32 FASSettingsValues::*;
	using FCheckState = ECheckBoxState FASSettingsValues::*;

	struct FQualitySetting
	{
		EASQualityGroup Group;
		FQualityValue Value;
		int32 Scalability::FQualityLevels::* LiveValue;
		const TCHAR* ConsoleVariable;
	};

	constexpr FQualitySetting IndividualQualitySettings[] = {
		{ EASQualityGroup::Texture, &FASSettingsValues::TextureQualityIndex, &Scalability::FQualityLevels::TextureQuality, TEXT("sg.TextureQuality") },
		{ EASQualityGroup::Effects, &FASSettingsValues::EffectsQualityIndex, &Scalability::FQualityLevels::EffectsQuality, TEXT("sg.EffectsQuality") },
		{ EASQualityGroup::Shadow, &FASSettingsValues::ShadowQualityIndex, &Scalability::FQualityLevels::ShadowQuality, TEXT("sg.ShadowQuality") },
		{ EASQualityGroup::AntiAliasing, &FASSettingsValues::AntiAliasingQualityIndex, &Scalability::FQualityLevels::AntiAliasingQuality, TEXT("sg.AntiAliasingQuality") },
		{ EASQualityGroup::GlobalIllumination, &FASSettingsValues::GlobalIlluminationQualityIndex, &Scalability::FQualityLevels::GlobalIlluminationQuality, TEXT("sg.GlobalIlluminationQuality") },
		{ EASQualityGroup::Reflection, &FASSettingsValues::ReflectionQualityIndex, &Scalability::FQualityLevels::ReflectionQuality, TEXT("sg.ReflectionQuality") },
	};

	void ReleaseCinematicConsoleOverrides()
	{
		for (const FQualitySetting& Quality : IndividualQualitySettings)
		{
			IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Quality.ConsoleVariable);
			if (Variable && Variable->GetInt() > UASGraphicsPresetSettings::MaxPlayerQualityLevel &&
				(Variable->GetFlags() & ECVF_SetByMask) == ECVF_SetByConsole)
			{
				// GameUserSettings applies at scalability priority. A console override would otherwise stay active and be saved.
				Variable->Unset(ECVF_SetByConsole);
			}
		}
	}

	void FillComboOptions(UComboBoxString* Combo, const TArray<FText>& Options)
	{
		if (!Combo) return;
		Combo->ClearOptions();
		for (const FText& Option : Options) Combo->AddOption(Option.ToString());
	}

	template <typename... TWidgets>
	void ValidateOptionalBindings(TObjectPtr<TWidgets>&... Widgets)
	{
		((Widgets = Cast<TWidgets>(static_cast<UObject*>(Widgets.Get()))), ...);
	}

	int32 ReadQuality(const int32 Index, const int32 Current)
	{
		constexpr int32 MaxQuality = UASGraphicsPresetSettings::MaxPlayerQualityLevel;
		return Index >= 0 && Index <= MaxQuality ? Index : FMath::Clamp(Current, 0, MaxQuality);
	}

	ECheckBoxState ToCheckState(bool bChecked)
	{
		return bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}

	int32 GetLegacyTabIndex(EASSettingsTab Tab)
	{
		switch (Tab)
		{
		case EASSettingsTab::Audio: return 1;
		case EASSettingsTab::Gameplay:
		case EASSettingsTab::Developer: return 2;
		case EASSettingsTab::KeyBindings: return 3;
		default: return 0;
		}
	}

	FASGraphicsPreset MakePresetFromValues(const FASSettingsValues& Values)
	{
		FASGraphicsPreset Preset;
		Preset.Shadow = Values.ShadowQualityIndex;
		Preset.Texture = Values.TextureQualityIndex;
		Preset.Effects = Values.EffectsQualityIndex;
		Preset.AntiAliasing = Values.AntiAliasingQualityIndex;
		Preset.GlobalIllumination = Values.GlobalIlluminationQualityIndex;
		Preset.Reflection = Values.ReflectionQualityIndex;
		return Preset;
	}

	void ApplyPresetToValues(const FASGraphicsPreset& Preset, FASSettingsValues& Values)
	{
		const FASGraphicsPreset Clamped = UASGraphicsPresetSettings::ClampPreset(Preset);
		Values.ShadowQualityIndex = Clamped.Shadow;
		Values.TextureQualityIndex = Clamped.Texture;
		Values.EffectsQualityIndex = Clamped.Effects;
		Values.AntiAliasingQualityIndex = Clamped.AntiAliasing;
		Values.GlobalIlluminationQualityIndex = Clamped.GlobalIllumination;
		Values.ReflectionQualityIndex = Clamped.Reflection;
	}
}

void UASSettingsWidget::AddDeveloperModeOption()
{
	// Kept for compatibility with callers using the preserved settings layouts.
}

void UASSettingsWidget::SetGameActionsVisible(bool bInGame)
{
	bGameActionsVisible = bInGame;
	if (GameActionsPanel)
	{
		GameActionsPanel->SetVisibility(bInGame ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (DeveloperMenuButton)
	{
		DeveloperMenuButton->SetVisibility(bInGame && ASDeveloperAccess::IsDeveloperUIEnabled()
			? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (LeaveRoomText)
	{
		LeaveRoomText->SetText(AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld())
			? NSLOCTEXT("ASInGameMenu", "LeaveForMainMenu", "메인 메뉴로 나가기")
			: NSLOCTEXT("ASInGameMenu", "LeaveRoom", "방 나가기"));
	}
}

UASSettingsViewModel& UASSettingsWidget::GetOrCreateViewModel()
{
	if (!SettingsViewModel) SettingsViewModel = NewObject<UASSettingsViewModel>(this);
	return *SettingsViewModel;
}

UASLocalSettingsSubsystem* UASSettingsWidget::GetLocalSettings() const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	return Player ? Player->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
}

void UASSettingsWidget::NativeOnInitialized()
{
	// Existing cooked-in widget trees may bind a same-named layout container to a new native property.
	ValidateOptionalBindings(DisplayTab, GraphicsTab, AudioTab, GameplayTab, KeyBindingsTab, DeveloperTab,
		MonitorRow, WindowModeRow, ResolutionRow, MaxFPSRow, VSyncRow, BrightnessRow,
		QualityRow, TextureQualityRow, EffectsQualityRow, ShadowQualityRow, AntiAliasingQualityRow,
		GlobalIlluminationQualityRow, ReflectionQualityRow, MasterVolumeRow, BGMVolumeRow, SFXVolumeRow,
		AmbientVolumeRow, MuteWhenUnfocusedRow, SmartCastRow, WalkToCastRow, RightClickAttackRow,
		CameraScrollSpeedRow, DamageNumberModeRow, DeveloperModeRow, CloseButton, ResetTabButton, PendingIndicator,
		FooterHintText, ConfirmPanel, ConfirmTitleText, ConfirmBodyText, ConfirmPrimaryButton, ConfirmSecondaryButton,
		ConfirmCancelButton, ConfirmPrimaryText, ConfirmSecondaryText, InfoTitleText, InfoDescriptionText, InfoNoteText,
		ApplyButtonText, GameActionsPanel, LeaveRoomButton, LeaveRoomText, DeveloperMenuButton);
	if (DeveloperTab) DeveloperTab->SetVisibility(ESlateVisibility::Collapsed);
	if (DeveloperModeRow) DeveloperModeRow->SetVisibility(ESlateVisibility::Collapsed);
	Super::NativeOnInitialized();
}

void UASSettingsWidget::NativeConstruct()
{
	GetOrCreateViewModel();
	Super::NativeConstruct();
	if (ApplyButton) ApplyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ApplyGameSettings);
	if (KeyBindingsButton) KeyBindingsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenKeyBindings);
	if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleBackRequested);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleLeaveRoomRequested);
	if (DeveloperMenuButton) DeveloperMenuButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleDeveloperMenuRequested);
	SetGameActionsVisible(bGameActionsVisible);
	if (QualityComboBox) QualityComboBox->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleOverallQualityChanged);
	for (UComboBoxString* Combo : { ShadowQualityComboBox.Get(), TextureQualityComboBox.Get(), EffectsQualityComboBox.Get(), AntiAliasingQualityComboBox.Get(), GlobalIlluminationQualityComboBox.Get(), ReflectionQualityComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleIndividualQualityChanged);
	}
	if (MasterVolumeSlider) MasterVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleVolumeChanged);
	if (BGMVolumeSlider) BGMVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleBGMVolumeChanged);
	if (SFXVolumeSlider) SFXVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleSFXVolumeChanged);
	if (AmbientVolumeSlider) AmbientVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleAmbientVolumeChanged);
	if (CameraScrollSpeedSlider) CameraScrollSpeedSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleCameraScrollSpeedChanged);
	if (BrightnessSlider) BrightnessSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleBrightnessChanged);
	if (DisplayTabButton) DisplayTabButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleDisplayTab);
	if (AudioTabButton) AudioTabButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleAudioTab);
	if (ControlsTabButton) ControlsTabButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleControlsTab);
	if (KeyBindingsTabButton) KeyBindingsTabButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleKeyBindingsTab);
	if (MuteWhenUnfocusedCheckBox) MuteWhenUnfocusedCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (WalkToCastCheckBox) WalkToCastCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	for (UComboBoxString* Combo : { WindowModeComboBox.Get(), ResolutionComboBox.Get(), MaxFPSComboBox.Get(), SmartCastComboBox.Get(), MonitorComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleSettingsSelectionChanged);
	}
	if (VSyncCheckBox) VSyncCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (DamageNumberModeCombo) DamageNumberModeCombo->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleDamageNumberModeSelectionChanged);
	if (KeyBindingsPanel) KeyBindingsPanel->SetMappingContext(KeyMappingContext);
	BindRows();
	RefreshSettings();
	ShowTab(EASSettingsTab::Display);
}

void UASSettingsWidget::NativeDestruct()
{
	UnbindRows();
	CommitImmediateSliders();
	bCloseAfterApply = false;
	if (SettingsViewModel) SettingsViewModel->SetActiveConfirm(EASSettingsConfirm::None);
	if (VideoConfirmation) VideoConfirmation->RemoveFromParent();
	if (ApplyButton) ApplyButton->OnClicked.RemoveDynamic(this, &ThisClass::ApplyGameSettings);
	if (KeyBindingsButton) KeyBindingsButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenKeyBindings);
	if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleBackRequested);
	if (LeaveRoomButton) LeaveRoomButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleLeaveRoomRequested);
	if (DeveloperMenuButton) DeveloperMenuButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleDeveloperMenuRequested);
	if (QualityComboBox) QualityComboBox->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleOverallQualityChanged);
	for (UComboBoxString* Combo : { ShadowQualityComboBox.Get(), TextureQualityComboBox.Get(), EffectsQualityComboBox.Get(), AntiAliasingQualityComboBox.Get(), GlobalIlluminationQualityComboBox.Get(), ReflectionQualityComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleIndividualQualityChanged);
	}
	if (MasterVolumeSlider) MasterVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleVolumeChanged);
	if (BGMVolumeSlider) BGMVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleBGMVolumeChanged);
	if (SFXVolumeSlider) SFXVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleSFXVolumeChanged);
	if (AmbientVolumeSlider) AmbientVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleAmbientVolumeChanged);
	if (CameraScrollSpeedSlider) CameraScrollSpeedSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleCameraScrollSpeedChanged);
	if (BrightnessSlider) BrightnessSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleBrightnessChanged);
	if (DisplayTabButton) DisplayTabButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleDisplayTab);
	if (AudioTabButton) AudioTabButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleAudioTab);
	if (ControlsTabButton) ControlsTabButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleControlsTab);
	if (KeyBindingsTabButton) KeyBindingsTabButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleKeyBindingsTab);
	if (MuteWhenUnfocusedCheckBox) MuteWhenUnfocusedCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (WalkToCastCheckBox) WalkToCastCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
	for (UComboBoxString* Combo : { WindowModeComboBox.Get(), ResolutionComboBox.Get(), MaxFPSComboBox.Get(), SmartCastComboBox.Get(), MonitorComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleSettingsSelectionChanged);
	}
	if (VSyncCheckBox) VSyncCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (DamageNumberModeCombo) DamageNumberModeCombo->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleDamageNumberModeSelectionChanged);
	CloseKeyBindings();
	Super::NativeDestruct();
}

void UASSettingsWidget::HandleBackRequested()
{
	RequestClose();
}

void UASSettingsWidget::HandleLeaveRoomRequested()
{
	if (bGameActionsVisible && !IsConfirmActive()) OnLeaveRoomRequested.ExecuteIfBound();
}

void UASSettingsWidget::HandleDeveloperMenuRequested()
{
	if (bGameActionsVisible && !IsConfirmActive() && ASDeveloperAccess::IsDeveloperUIEnabled())
	{
		OnDeveloperMenuRequested.ExecuteIfBound();
	}
}

bool UASSettingsWidget::RequestClose()
{
	if (VideoConfirmation && VideoConfirmation->IsInViewport()) return false;
	if (ConfirmPanel && SettingsViewModel)
	{
		if (SettingsViewModel->GetActiveConfirm() != EASSettingsConfirm::None)
		{
			HandleConfirmCancel();
			return false;
		}
		if (SettingsViewModel->HasPendingChanges())
		{
			SettingsViewModel->SetActiveConfirm(EASSettingsConfirm::UnsavedClose);
			return false;
		}
	}
	CloseSettings();
	return true;
}

bool UASSettingsWidget::FocusForShortcuts()
{
	if (!bUseSettingsShortcuts || !IsFocusable()) return false;
	if (APlayerController* Player = GetOwningPlayer(); Player && Player->IsLocalPlayerController())
	{
		SetUserFocus(Player);
	}
	else SetKeyboardFocus();
	return true;
}

bool UASSettingsWidget::CanHandleShortcuts() const
{
	return bUseSettingsShortcuts && SettingsViewModel &&
		!UASLocalSettingsSubsystem::IsLocalPlayerCapturingKey(GetOwningLocalPlayer());
}

FReply UASSettingsWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// A focused Slate button can consume Enter before the event bubbles to the panel.
	if (CanHandleShortcuts() && (Event.GetKey() == ApplyKey || IsConfirmActive()))
	{
		return NativeOnKeyDown(Geometry, Event);
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UASSettingsWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (!CanHandleShortcuts()) return Super::NativeOnKeyDown(Geometry, Event);
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape) return Super::NativeOnKeyDown(Geometry, Event);
	if (Key != PrevTabKey && Key != NextTabKey && Key != ResetTabKey && Key != ApplyKey)
	{
		return Super::NativeOnKeyDown(Geometry, Event);
	}
	if (IsConfirmActive() || (VideoConfirmation && VideoConfirmation->IsInViewport())) return FReply::Handled();
	if (Key == PrevTabKey || Key == NextTabKey)
	{
		const EASSettingsTab Tab = SettingsViewModel->GetActiveTab();
		const EASSettingsTab Adjacent = GetAdjacentTab(Tab, Key == PrevTabKey ? -1 : 1);
		if (Adjacent != Tab)
		{
			FocusForShortcuts();
			ShowTab(Adjacent);
		}
	}
	else if (!Event.IsRepeat() && Key == ResetTabKey) HandleResetRequested();
	else if (!Event.IsRepeat() && SettingsViewModel->HasPendingChanges()) ApplyGameSettings();
	return FReply::Handled();
}

EASSettingsTab UASSettingsWidget::GetAdjacentTab(EASSettingsTab Tab, int32 Direction)
{
	return static_cast<EASSettingsTab>(FMath::Clamp(static_cast<int32>(Tab) + FMath::Sign(Direction),
		static_cast<int32>(EASSettingsTab::Display), static_cast<int32>(EASSettingsTab::KeyBindings)));
}

void UASSettingsWidget::CloseSettings()
{
	CommitImmediateSliders();
	RefreshSettings();
	CloseKeyBindings();
	OnBackRequested.ExecuteIfBound();
}

void UASSettingsWidget::HandleResetRequested()
{
	if (ConfirmPanel && SettingsViewModel && SettingsViewModel->CanResetActiveTab() &&
		SettingsViewModel->GetActiveConfirm() == EASSettingsConfirm::None)
	{
		SettingsViewModel->SetActiveConfirm(EASSettingsConfirm::ResetTab);
	}
}

void UASSettingsWidget::HandleConfirmPrimary()
{
	if (!SettingsViewModel) return;
	const EASSettingsConfirm Confirm = SettingsViewModel->GetActiveConfirm();
	SettingsViewModel->SetActiveConfirm(EASSettingsConfirm::None);
	if (Confirm == EASSettingsConfirm::ResetTab)
	{
		ResetActiveTab();
		FocusForShortcuts();
	}
	else if (Confirm == EASSettingsConfirm::UnsavedClose)
	{
		bCloseAfterApply = true;
		ApplyGameSettings();
	}
}

void UASSettingsWidget::HandleConfirmSecondary()
{
	if (!SettingsViewModel || SettingsViewModel->GetActiveConfirm() != EASSettingsConfirm::UnsavedClose) return;
	HandleConfirmCancel();
	CloseSettings();
}

void UASSettingsWidget::HandleConfirmCancel()
{
	if (!IsConfirmActive()) return;
	const bool bReset = SettingsViewModel->GetActiveConfirm() == EASSettingsConfirm::ResetTab;
	SettingsViewModel->SetActiveConfirm(EASSettingsConfirm::None);
	UButton* FocusButton = bReset ? ResetTabButton.Get() : (CloseButton ? CloseButton.Get() : BackButton.Get());
	if (FocusButton) FocusButton->SetKeyboardFocus();
}

FASSettingsValues UASSettingsWidget::GetDefaultValues(int32 MonitorIndex, int32 ResolutionIndex, int32 UnlimitedFPSIndex)
{
	FASSettingsValues Values;
	const UASLocalSettingsSaveGame* Local = GetDefault<UASLocalSettingsSaveGame>();
	const UASSkillSettingsSaveGame* Skills = GetDefault<UASSkillSettingsSaveGame>();
	const UASGraphicsPresetSettings* Graphics = GetDefault<UASGraphicsPresetSettings>();
	Values.MonitorIndex = MonitorIndex;
	Values.ResolutionIndex = ResolutionIndex;
	Values.WindowModeIndex = static_cast<int32>(GetDefault<UASDisplayDefaultsSettings>()->FirstRunWindowMode.GetValue());
	Values.MaxFPSIndex = UnlimitedFPSIndex;
	Values.VSyncState = ECheckBoxState::Unchecked;
	Values.Brightness = Local->Brightness;
	if (!Graphics->Presets.IsEmpty())
	{
		Values.OverallQualityIndex = FMath::Clamp(Graphics->DefaultPresetIndex, 0, Graphics->Presets.Num() - 1);
		ApplyPresetToValues(Graphics->Presets[Values.OverallQualityIndex], Values);
	}
	Values.MasterVolume = Local->MasterVolume;
	Values.BGMVolume = Local->BGMVolume;
	Values.SFXVolume = Local->SFXVolume;
	Values.AmbientVolume = GetDefault<UASAmbientAudioSettings>()->DefaultAmbientVolume;
	Values.MuteWhenUnfocusedState = ToCheckState(Local->bMuteWhenUnfocused);
	Values.SmartCastIndex = Skills->CastMode;
	Values.WalkToCastState = ToCheckState(Skills->bWalkToCastWhenOutOfRange);
	Values.RightClickAttackState = ToCheckState(Local->bRightClickAttackEnabled);
	Values.CameraScrollSpeed = Local->CameraScrollSpeed;
	Values.DamageNumberMode = Local->DamageNumberMode;
	return Values;
}

FASSettingsValues UASSettingsWidget::GetAvailableDefaults(int32 DefaultResolutionIndex) const
{
	return GetDefaultValues(Monitors.IndexOfByPredicate([](const FMonitorInfo& Monitor) { return Monitor.bIsPrimary; }),
		DefaultResolutionIndex, FrameRates.IndexOfByKey(0.0f));
}

int32 UASSettingsWidget::ResolveDefaultResolutionIndex(bool bAddOption)
{
	if (DefaultResolution.X <= 0 || DefaultResolution.Y <= 0) return INDEX_NONE;
	const int32 ExistingIndex = Resolutions.IndexOfByKey(DefaultResolution);
	if (ExistingIndex != INDEX_NONE || !bAddOption) return ExistingIndex;
	const int32 NewIndex = Resolutions.Add(DefaultResolution);
	PopulateResolutionOptions();
	return NewIndex;
}

void UASSettingsWidget::ResetActiveTab()
{
	TGuardValue<bool> Updating(bUpdatingUI, true);
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	UASLocalSettingsSubsystem* Local = GetLocalSettings();
	const EASSettingsTab ActiveTab = SettingsViewModel->GetActiveTab();
	const FASSettingsValues Defaults = GetAvailableDefaults(ResolveDefaultResolutionIndex(ActiveTab == EASSettingsTab::Display));
	switch (ActiveTab)
	{
	case EASSettingsTab::Display:
		Values.WindowModeIndex = Defaults.WindowModeIndex;
		Values.MonitorIndex = Defaults.MonitorIndex;
		Values.MaxFPSIndex = Defaults.MaxFPSIndex;
		Values.VSyncState = Defaults.VSyncState;
		if (Defaults.ResolutionIndex != INDEX_NONE) Values.ResolutionIndex = Defaults.ResolutionIndex;
		if (Local)
		{
			Local->SetBrightness(Defaults.Brightness);
			Values.Brightness = Local->GetBrightness();
		}
		break;
	case EASSettingsTab::Graphics:
		if (Defaults.OverallQualityIndex == INDEX_NONE) return;
		Values.OverallQualityIndex = Defaults.OverallQualityIndex;
		for (const FQualitySetting& Quality : IndividualQualitySettings) Values.*Quality.Value = Defaults.*Quality.Value;
		break;
	case EASSettingsTab::Audio:
		if (Local)
		{
			Local->SetMasterVolume(Defaults.MasterVolume, false);
			Local->SetBGMVolume(Defaults.BGMVolume, false);
			Local->SetSFXVolume(Defaults.SFXVolume, false);
			Local->SetAmbientVolume(Defaults.AmbientVolume, false);
			Local->SetMuteWhenUnfocused(Defaults.MuteWhenUnfocusedState == ECheckBoxState::Checked);
			Values.MasterVolume = Local->GetMasterVolume();
			Values.BGMVolume = Local->GetBGMVolume();
			Values.SFXVolume = Local->GetSFXVolume();
			Values.AmbientVolume = Local->GetAmbientVolume();
			Values.MuteWhenUnfocusedState = ToCheckState(Local->IsMuteWhenUnfocused());
		}
		break;
	case EASSettingsTab::Gameplay:
		if (Local)
		{
			Local->SetCameraScrollSpeed(Defaults.CameraScrollSpeed, false);
			Local->SetRightClickAttackEnabled(Defaults.RightClickAttackState == ECheckBoxState::Checked);
			Local->SetDamageNumberMode(Defaults.DamageNumberMode);
			Values.CameraScrollSpeed = Local->GetCameraScrollSpeed();
			Values.RightClickAttackState = ToCheckState(Local->IsRightClickAttackEnabled());
			Values.DamageNumberMode = Local->GetDamageNumberMode();
		}
		if (UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
		{
			Skills->SetCastMode(static_cast<EASSkillCastMode>(Defaults.SmartCastIndex));
			Skills->SetWalkToCastWhenOutOfRange(Defaults.WalkToCastState == ECheckBoxState::Checked);
			Values.SmartCastIndex = static_cast<int32>(Skills->GetCastMode());
			Values.WalkToCastState = ToCheckState(Skills->GetWalkToCastWhenOutOfRange());
		}
		break;
	case EASSettingsTab::KeyBindings:
		if (UASKeyBindingsWidget* Panel = KeyBindingsPanel ? KeyBindingsPanel.Get() : KeyBindingsWidget.Get())
		{
			Panel->ResetKeys();
		}
		else if (Local)
		{
			Local->ResetMappedKeys(KeyMappingContext);
			Local->ResetMenuShortcutKeys();
		}
		return;
	case EASSettingsTab::Developer:
	default:
		return;
	}
	SettingsViewModel->RefreshValues(Values);
}

void UASSettingsWidget::CloseKeyBindings()
{
	if (KeyBindingsWidget) KeyBindingsWidget->RemoveFromParent();
}

int32 UASSettingsWidget::FindCurrentMonitorIndex(UGameUserSettings* Settings) const
{
	FIntPoint Point = Settings ? Settings->GetWindowPosition() : FIntPoint::ZeroValue;
	if (GEngine && GEngine->GameViewport)
	{
		if (const TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow())
		{
			const FVector2D Center = Window->GetPositionInScreen() + Window->GetSizeInScreen() * 0.5;
			Point = FIntPoint(FMath::RoundToInt(Center.X), FMath::RoundToInt(Center.Y));
		}
	}
	return UASLocalSettingsSubsystem::FindMonitorIndexForPoint(Monitors, Point);
}

FIntPoint UASSettingsWidget::GetCurrentResolution(const UGameUserSettings& Settings) const
{
	const FIntPoint StoredResolution = Settings.GetScreenResolution();
	if (StoredResolution.X > 0 && StoredResolution.Y > 0) return StoredResolution;
	if (const UWorld* World = GetWorld())
	{
		if (const UGameViewportClient* Viewport = World->GetGameViewport())
		{
			FVector2D Size = FVector2D::ZeroVector;
			Viewport->GetViewportSize(Size);
			if (Size.X > 0 && Size.Y > 0) return FIntPoint(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y));
		}
	}
	return GetDefault<UASDisplayDefaultsSettings>()->FirstRunResolution;
}

void UASSettingsWidget::PopulateOptions(FIntPoint CurrentResolution)
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings) return;
	const auto PopulateChoice = [](UComboBoxString* Combo, UASSettingChoiceRow* Row, const TArray<FText>& Options)
	{
		FillComboOptions(Combo, Options);
		if (Row) Row->SetOptions(Options);
	};
	PopulateChoice(WindowModeComboBox, WindowModeRow, FViewModel::GetWindowModeOptions());
	FDisplayMetrics Metrics;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().GetDisplayMetrics(Metrics);
	Monitors = Metrics.MonitorInfo;
	TArray<FText> MonitorOptions;
	for (int32 Index = 0; Index < Monitors.Num(); ++Index)
	{
		MonitorOptions.Add(FText::FromString(UASLocalSettingsSubsystem::MakeMonitorLabel(Monitors[Index], Index)));
	}
	PopulateChoice(MonitorComboBox, MonitorRow, MonitorOptions);
	if (MonitorComboBox) MonitorComboBox->SetIsEnabled(Monitors.Num() > 1);
	if (MonitorRow) MonitorRow->SetRowEnabled(Monitors.Num() > 1);

	const UASDisplayDefaultsSettings* DisplayDefaults = GetDefault<UASDisplayDefaultsSettings>();
	Resolutions = UASDisplayDefaultsSettings::BuildResolutionList(DisplayDefaults->ResolutionOptions, CurrentResolution);
	DefaultResolution = DisplayDefaults->ResolveDefaultResolution(Monitors, Settings->GetDesktopResolution());
	if (DefaultResolution.X <= 0 || DefaultResolution.Y <= 0) DefaultResolution = DisplayDefaults->FirstRunResolution;
	PopulateResolutionOptions();

	FrameRates = { 30.0f, 60.0f, 90.0f, 120.0f, 144.0f, 165.0f, 240.0f };
	if (Settings->GetFrameRateLimit() > 0.0f) FrameRates.AddUnique(Settings->GetFrameRateLimit());
	FrameRates.Sort();
	FrameRates.Add(0.0f);
	TArray<FText> FrameRateOptions;
	for (const float Rate : FrameRates) FrameRateOptions.Add(FViewModel::GetFrameRateOptionText(Rate));
	PopulateChoice(MaxFPSComboBox, MaxFPSRow, FrameRateOptions);

	TArray<FText> PresetOptions;
	for (const FASGraphicsPreset& Preset : GetDefault<UASGraphicsPresetSettings>()->Presets)
	{
		PresetOptions.Add(Preset.DisplayName);
	}
	if (QualityRow) QualityRow->SetOptions(PresetOptions);
	if (QualityComboBox)
	{
		PresetOptions.Add(FViewModel::GetLegacyCustomQualityOption());
		FillComboOptions(QualityComboBox, PresetOptions);
	}
	UComboBoxString* const LegacyQualityCombos[] = { TextureQualityComboBox, EffectsQualityComboBox, ShadowQualityComboBox,
		AntiAliasingQualityComboBox, GlobalIlluminationQualityComboBox, ReflectionQualityComboBox };
	const auto QualityRows = GetIndividualQualityRows();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(IndividualQualitySettings); ++Index)
	{
		const auto& Options = FViewModel::GetQualityLevelOptions(FViewModel::IsLowestQualityOff(IndividualQualitySettings[Index].Group));
		FillComboOptions(LegacyQualityCombos[Index], Options);
		if (QualityRows[Index]) QualityRows[Index]->SetOptions(Options);
	}
	PopulateChoice(SmartCastComboBox, SmartCastRow, FViewModel::GetSmartCastOptions());
	PopulateChoice(DamageNumberModeCombo, DamageNumberModeRow, FViewModel::GetDamageNumberModeOptions());
}

void UASSettingsWidget::PopulateResolutionOptions()
{
	TArray<FText> Options;
	for (const FIntPoint& Resolution : Resolutions) Options.Add(FViewModel::GetResolutionOptionText(Resolution));
	FillComboOptions(ResolutionComboBox, Options);
	if (ResolutionRow) ResolutionRow->SetOptions(Options);
}

void UASSettingsWidget::RefreshSettings()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings || !SettingsViewModel) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	const FIntPoint CurrentResolution = GetCurrentResolution(*Settings);
	PopulateOptions(CurrentResolution);
	FASSettingsValues Values;
	Values.WindowModeIndex = static_cast<int32>(Settings->GetFullscreenMode());
	Values.ResolutionIndex = Resolutions.IndexOfByKey(CurrentResolution);
	Values.MaxFPSIndex = FrameRates.IndexOfByKey(Settings->GetFrameRateLimit());
	Values.MonitorIndex = FindCurrentMonitorIndex(Settings);
	constexpr int32 MaxQuality = UASGraphicsPresetSettings::MaxPlayerQualityLevel;
	const Scalability::FQualityLevels LiveQuality = Scalability::GetQualityLevels();
	for (const FQualitySetting& Quality : IndividualQualitySettings)
	{
		Values.*Quality.Value = FMath::Clamp(LiveQuality.*Quality.LiveValue, 0, MaxQuality);
	}
	Values.OverallQualityIndex = UASGraphicsPresetSettings::FindMatchingPreset(
		GetDefault<UASGraphicsPresetSettings>()->Presets, MakePresetFromValues(Values));
	if (Values.OverallQualityIndex == INDEX_NONE && !HasSettingRows())
	{
		Values.OverallQualityIndex = GetDefault<UASGraphicsPresetSettings>()->Presets.Num();
	}
	Values.VSyncState = ToCheckState(Settings->IsVSyncEnabled());
	if (const UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
	{
		Values.SmartCastIndex = static_cast<int32>(Skills->GetCastMode());
		Values.WalkToCastState = ToCheckState(Skills->GetWalkToCastWhenOutOfRange());
	}
	if (const UASLocalSettingsSubsystem* Local = GetLocalSettings())
	{
		Values.MasterVolume = Local->GetMasterVolume();
		Values.BGMVolume = Local->GetBGMVolume();
		Values.SFXVolume = Local->GetSFXVolume();
		Values.AmbientVolume = Local->GetAmbientVolume();
		Values.RightClickAttackState = ToCheckState(Local->IsRightClickAttackEnabled());
		Values.DamageNumberMode = Local->GetDamageNumberMode();
		Values.CameraScrollSpeed = Local->GetCameraScrollSpeed();
		Values.Brightness = Local->GetBrightness();
		Values.MuteWhenUnfocusedState = ToCheckState(Local->IsMuteWhenUnfocused());
	}
	PopulateRowRanges();
	SettingsViewModel->SetAppliedValues(Values, true);
	RefreshLegacyDisplay();
}

void UASSettingsWidget::PopulateRowRanges()
{
	constexpr float DisplaySliderStep = 0.05f;
	for (USlider* Slider : { MasterVolumeSlider.Get(), BGMVolumeSlider.Get(), SFXVolumeSlider.Get(), AmbientVolumeSlider.Get() })
	{
		if (Slider) { Slider->SetMinValue(0.0f); Slider->SetMaxValue(1.0f); }
	}
	if (CameraScrollSpeedSlider)
	{
		CameraScrollSpeedSlider->SetMinValue(UASLocalSettingsSubsystem::MinCameraScrollSpeed);
		CameraScrollSpeedSlider->SetMaxValue(UASLocalSettingsSubsystem::MaxCameraScrollSpeed);
		CameraScrollSpeedSlider->SetStepSize(DisplaySliderStep);
	}
	if (BrightnessSlider)
	{
		BrightnessSlider->SetMinValue(UASLocalSettingsSubsystem::MinBrightness);
		BrightnessSlider->SetMaxValue(UASLocalSettingsSubsystem::MaxBrightness);
		BrightnessSlider->SetStepSize(DisplaySliderStep);
	}
	if (CameraScrollSpeedRow)
	{
		CameraScrollSpeedRow->SetRange(UASLocalSettingsSubsystem::MinCameraScrollSpeed,
			UASLocalSettingsSubsystem::MaxCameraScrollSpeed, DisplaySliderStep);
	}
	if (BrightnessRow)
	{
		BrightnessRow->SetRange(UASLocalSettingsSubsystem::MinBrightness, UASLocalSettingsSubsystem::MaxBrightness, DisplaySliderStep);
	}
}

bool UASSettingsWidget::HasSettingRows() const
{
	return MonitorRow || WindowModeRow || ResolutionRow || MaxFPSRow || VSyncRow || BrightnessRow ||
		QualityRow || TextureQualityRow || EffectsQualityRow || ShadowQualityRow || AntiAliasingQualityRow ||
		GlobalIlluminationQualityRow || ReflectionQualityRow || MasterVolumeRow || BGMVolumeRow || SFXVolumeRow ||
		AmbientVolumeRow || MuteWhenUnfocusedRow || SmartCastRow || WalkToCastRow || RightClickAttackRow ||
		CameraScrollSpeedRow || DamageNumberModeRow;
}

bool UASSettingsWidget::IsConfirmActive() const
{
	return SettingsViewModel && SettingsViewModel->GetActiveConfirm() != EASSettingsConfirm::None;
}

TArray<UASSettingsTabButton*, TInlineAllocator<5>> UASSettingsWidget::GetTabButtons() const
{
	return { DisplayTab, GraphicsTab, AudioTab, GameplayTab, KeyBindingsTab };
}

TArray<UASSettingChoiceRow*, TInlineAllocator<6>> UASSettingsWidget::GetIndividualQualityRows() const
{
	return { TextureQualityRow, EffectsQualityRow, ShadowQualityRow, AntiAliasingQualityRow,
		GlobalIlluminationQualityRow, ReflectionQualityRow };
}

template <typename FVisitor>
void UASSettingsWidget::VisitSettingRows(const FVisitor& Visit) const
{
	using FValues = FASSettingsValues;
	using ETab = EASSettingsTab;
	Visit(ETab::Display, MonitorRow.Get(), &FValues::MonitorIndex);
	Visit(ETab::Display, WindowModeRow.Get(), &FValues::WindowModeIndex);
	Visit(ETab::Display, ResolutionRow.Get(), &FValues::ResolutionIndex);
	Visit(ETab::Display, MaxFPSRow.Get(), &FValues::MaxFPSIndex);
	Visit(ETab::Display, VSyncRow.Get(), &FValues::VSyncState);
	Visit(ETab::Display, BrightnessRow.Get(), &FValues::Brightness);
	Visit(ETab::Graphics, QualityRow.Get(), &FValues::OverallQualityIndex);
	const auto QualityRows = GetIndividualQualityRows();
	for (int32 Index = 0; Index < QualityRows.Num(); ++Index)
	{
		Visit(ETab::Graphics, QualityRows[Index], IndividualQualitySettings[Index].Value);
	}
	Visit(ETab::Audio, MasterVolumeRow.Get(), &FValues::MasterVolume);
	Visit(ETab::Audio, BGMVolumeRow.Get(), &FValues::BGMVolume);
	Visit(ETab::Audio, SFXVolumeRow.Get(), &FValues::SFXVolume);
	Visit(ETab::Audio, AmbientVolumeRow.Get(), &FValues::AmbientVolume);
	Visit(ETab::Audio, MuteWhenUnfocusedRow.Get(), &FValues::MuteWhenUnfocusedState);
	Visit(ETab::Gameplay, SmartCastRow.Get(), &FValues::SmartCastIndex);
	Visit(ETab::Gameplay, WalkToCastRow.Get(), &FValues::WalkToCastState);
	Visit(ETab::Gameplay, RightClickAttackRow.Get(), &FValues::RightClickAttackState);
	Visit(ETab::Gameplay, CameraScrollSpeedRow.Get(), &FValues::CameraScrollSpeed);
	Visit(ETab::Gameplay, DamageNumberModeRow.Get(), &FValues::DamageNumberMode);
}

void UASSettingsWidget::BindRows()
{
	using FFields = FViewModel::FFieldNotificationClassDescriptor;
	const auto Changed = INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateUObject(this, &ThisClass::HandleViewModelChanged);
	for (const auto Field : { FFields::SettingsValues, FFields::ActiveTab, FFields::bHasPendingChanges,
		FFields::FooterHintText, FFields::ActiveConfirm, FFields::bCanResetActiveTab })
	{
		SettingsViewModel->AddFieldValueChangedDelegate(Field, Changed);
	}

	for (UASSettingsTabButton* Tab : GetTabButtons())
	{
		if (Tab) Tab->OnTabClicked.AddUObject(this, &ThisClass::ShowTab);
	}
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleBackRequested);
	if (ResetTabButton) ResetTabButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleResetRequested);
	if (ConfirmPrimaryButton) ConfirmPrimaryButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleConfirmPrimary);
	if (ConfirmSecondaryButton) ConfirmSecondaryButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleConfirmSecondary);
	if (ConfirmCancelButton) ConfirmCancelButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleConfirmCancel);

	const auto BindDraftChoice = [this](UASSettingChoiceRow* Row, FQualityValue Field)
	{
		if (!Row) return;
		Row->OnSelectionChanged.AddWeakLambda(this, [this, Field](int32 Index)
		{
			UpdateDraft([Field, Index](FASSettingsValues& Values) { Values.*Field = Index; });
		});
	};
	BindDraftChoice(MonitorRow, &FASSettingsValues::MonitorIndex);
	BindDraftChoice(WindowModeRow, &FASSettingsValues::WindowModeIndex);
	BindDraftChoice(ResolutionRow, &FASSettingsValues::ResolutionIndex);
	BindDraftChoice(MaxFPSRow, &FASSettingsValues::MaxFPSIndex);
	if (VSyncRow)
	{
		VSyncRow->OnToggled.AddWeakLambda(this, [this](bool bEnabled)
		{
			UpdateDraft([bEnabled](FASSettingsValues& Values) { Values.VSyncState = ToCheckState(bEnabled); });
		});
	}

	if (QualityRow) QualityRow->OnSelectionChanged.AddUObject(this, &ThisClass::SelectOverallQuality);
	if (auto* Selector = Cast<UASSettingSelectorRow>(QualityRow.Get()))
	{
		Selector->OnStepFromCustom.AddUObject(this, &ThisClass::StepFromCustomQuality);
	}
	const auto QualityRows = GetIndividualQualityRows();
	for (int32 Index = 0; Index < QualityRows.Num(); ++Index)
	{
		if (UASSettingChoiceRow* Row = QualityRows[Index])
		{
			const FQualityValue Field = IndividualQualitySettings[Index].Value;
			Row->OnSelectionChanged.AddWeakLambda(this, [this, Field](int32 Selected) { SelectIndividualQuality(Field, Selected); });
		}
	}

	using FToggleSetter = void (UASLocalSettingsSubsystem::*)(bool);
	const auto BindLocalToggle = [this](UASSettingToggleRow* Row, FCheckState Field, FToggleSetter Setter)
	{
		if (!Row) return;
		Row->OnToggled.AddWeakLambda(this, [this, Field, Setter](bool bEnabled)
		{
			if (IsConfirmActive()) return;
			if (UASLocalSettingsSubsystem* Local = GetLocalSettings())
			{
				(Local->*Setter)(bEnabled);
				UpdateDraft([Field, bEnabled](FASSettingsValues& Values) { Values.*Field = ToCheckState(bEnabled); });
			}
		});
	};
	BindLocalToggle(MuteWhenUnfocusedRow, &FASSettingsValues::MuteWhenUnfocusedState, &UASLocalSettingsSubsystem::SetMuteWhenUnfocused);
	BindLocalToggle(RightClickAttackRow, &FASSettingsValues::RightClickAttackState, &UASLocalSettingsSubsystem::SetRightClickAttackEnabled);
	if (WalkToCastRow)
	{
		WalkToCastRow->OnToggled.AddWeakLambda(this, [this](bool bEnabled)
		{
			if (IsConfirmActive()) return;
			if (UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
			{
				Skills->SetWalkToCastWhenOutOfRange(bEnabled);
				UpdateDraft([bEnabled](FASSettingsValues& Values) { Values.WalkToCastState = ToCheckState(bEnabled); });
			}
		});
	}
	if (SmartCastRow)
	{
		SmartCastRow->OnSelectionChanged.AddWeakLambda(this, [this](int32 Index)
		{
			if (IsConfirmActive() || !FViewModel::GetSmartCastOptions().IsValidIndex(Index)) return;
			if (UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
			{
				Skills->SetCastMode(static_cast<EASSkillCastMode>(Index));
				UpdateDraft([Index](FASSettingsValues& Values) { Values.SmartCastIndex = Index; });
			}
		});
	}
	if (DamageNumberModeRow)
	{
		DamageNumberModeRow->OnSelectionChanged.AddWeakLambda(this, [this](int32 Index)
		{
			if (IsConfirmActive()) return;
			if (UASLocalSettingsSubsystem* Local = GetLocalSettings())
			{
				SettingsViewModel->SelectDamageNumberMode(Index);
				SettingsViewModel->ApplyDamageNumberMode(*Local);
			}
		});
	}
	BindImmediateSlider(BrightnessRow, &FASSettingsValues::Brightness, &UASLocalSettingsSubsystem::SetBrightness);
	BindImmediateSlider(MasterVolumeRow, &FASSettingsValues::MasterVolume, &UASLocalSettingsSubsystem::SetMasterVolume);
	BindImmediateSlider(BGMVolumeRow, &FASSettingsValues::BGMVolume, &UASLocalSettingsSubsystem::SetBGMVolume);
	BindImmediateSlider(SFXVolumeRow, &FASSettingsValues::SFXVolume, &UASLocalSettingsSubsystem::SetSFXVolume);
	BindImmediateSlider(AmbientVolumeRow, &FASSettingsValues::AmbientVolume, &UASLocalSettingsSubsystem::SetAmbientVolume);
	BindImmediateSlider(CameraScrollSpeedRow, &FASSettingsValues::CameraScrollSpeed, &UASLocalSettingsSubsystem::SetCameraScrollSpeed);
	if (KeyBindingsPanel && HasInfoPanel()) KeyBindingsPanel->OnKeyRowFocused.AddUObject(this, &ThisClass::FocusKeyRow);
	VisitSettingRows([this](EASSettingsTab, auto* Row, auto Field)
	{
		if (!Row) return;
		if (HasInfoPanel()) Row->OnRowFocused.AddUObject(this, &ThisClass::FocusSettingRow);
		if (!Row->HasResetButton()) return;
		bHasRowResets = true;
		Row->OnResetRequested.AddWeakLambda(this, [this, Row, Field]
		{
			if (!SettingsViewModel || bUpdatingUI || IsConfirmActive() ||
				(VideoConfirmation && VideoConfirmation->IsInViewport())) return;
			const int32 ResolutionIndex = ResolveDefaultResolutionIndex(Row == static_cast<UASSettingRowWidget*>(ResolutionRow.Get()));
			const FASSettingsValues Defaults = GetAvailableDefaults(ResolutionIndex);
			const auto DefaultValue = Defaults.*Field;
			using FRow = std::remove_pointer_t<decltype(Row)>;
			if constexpr (std::is_same_v<FRow, UASSettingChoiceRow>)
			{
				const int32 Index = static_cast<int32>(DefaultValue);
				if (Index != INDEX_NONE) Row->OnSelectionChanged.Broadcast(Index);
			}
			else if constexpr (std::is_same_v<FRow, UASSettingSliderRow>)
			{
				Row->OnValueChanged.Broadcast(DefaultValue);
				CommitImmediateSliders();
			}
			else if constexpr (std::is_same_v<decltype(DefaultValue), const ECheckBoxState>)
			{
				Row->OnToggled.Broadcast(DefaultValue == ECheckBoxState::Checked);
			}
			else Row->OnToggled.Broadcast(DefaultValue);
		});
	});
}

void UASSettingsWidget::BindImmediateSlider(UASSettingSliderRow* Row, float FASSettingsValues::* Field,
	void (UASLocalSettingsSubsystem::* Setter)(float, bool))
{
	if (!Row) return;
	Row->OnValueChanged.AddWeakLambda(this, [this, Field, Setter](float Value)
	{
		if (IsConfirmActive()) return;
		if (UASLocalSettingsSubsystem* Local = GetLocalSettings())
		{
			(Local->*Setter)(Value, false);
			bHasUnflushedSliderChanges = true;
			UpdateDraft([Field, Value](FASSettingsValues& Values) { Values.*Field = Value; });
		}
	});
	Row->OnValueCommitted.AddWeakLambda(this, [this](float) { CommitImmediateSliders(); });
}

void UASSettingsWidget::CommitImmediateSliders()
{
	if (!bHasUnflushedSliderChanges) return;
	if (UASLocalSettingsSubsystem* Local = GetLocalSettings()) Local->FlushSettings();
	bHasUnflushedSliderChanges = false;
}

void UASSettingsWidget::UnbindRows()
{
	if (SettingsViewModel) SettingsViewModel->RemoveAllFieldValueChangedDelegates(this);
	for (UASSettingsTabButton* Tab : GetTabButtons())
	{
		if (Tab) Tab->OnTabClicked.RemoveAll(this);
	}
	for (UASSettingChoiceRow* Row : { MonitorRow.Get(), WindowModeRow.Get(), ResolutionRow.Get(),
		MaxFPSRow.Get(), SmartCastRow.Get(), DamageNumberModeRow.Get() })
	{
		if (Row) Row->OnSelectionChanged.RemoveAll(this);
	}
	for (UASSettingToggleRow* Row : { VSyncRow.Get(), MuteWhenUnfocusedRow.Get(), WalkToCastRow.Get(),
		RightClickAttackRow.Get() })
	{
		if (Row) Row->OnToggled.RemoveAll(this);
	}
	if (QualityRow) QualityRow->OnSelectionChanged.RemoveAll(this);
	if (auto* Selector = Cast<UASSettingSelectorRow>(QualityRow.Get())) Selector->OnStepFromCustom.RemoveAll(this);
	for (UASSettingChoiceRow* Row : GetIndividualQualityRows())
	{
		if (Row) Row->OnSelectionChanged.RemoveAll(this);
	}
	for (UASSettingSliderRow* Row : { BrightnessRow.Get(), MasterVolumeRow.Get(), BGMVolumeRow.Get(), SFXVolumeRow.Get(),
		AmbientVolumeRow.Get(), CameraScrollSpeedRow.Get() })
	{
		if (!Row) continue;
		Row->OnValueChanged.RemoveAll(this);
		Row->OnValueCommitted.RemoveAll(this);
	}
	if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleBackRequested);
	if (ResetTabButton) ResetTabButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleResetRequested);
	if (ConfirmPrimaryButton) ConfirmPrimaryButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleConfirmPrimary);
	if (ConfirmSecondaryButton) ConfirmSecondaryButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleConfirmSecondary);
	if (ConfirmCancelButton) ConfirmCancelButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleConfirmCancel);
	if (KeyBindingsPanel) KeyBindingsPanel->OnKeyRowFocused.RemoveAll(this);
	VisitSettingRows([this](EASSettingsTab, UASSettingRowWidget* Row, auto)
	{
		if (!Row) return;
		Row->OnRowFocused.RemoveAll(this);
		Row->OnResetRequested.RemoveAll(this);
	});
	InfoTab.Reset();
	InfoRow.Reset();
	InfoKeyRow.Reset();
	bHasRowResets = false;
}

void UASSettingsWidget::HandleViewModelChanged(UObject*, UE::FieldNotification::FFieldId)
{
	RefreshRows();
}

void UASSettingsWidget::RefreshRows()
{
	const FASSettingsValues& Values = SettingsViewModel->GetSettingsValues();
	const FASSettingsValues& Applied = SettingsViewModel->GetAppliedValues();
	const auto RefreshDeferred = [&Values, &Applied](auto* Row, FQualityValue Field)
	{
		if (!Row) return;
		Row->SetSelectedIndex(Values.*Field);
		Row->SetChangedMarkerVisible(Values.*Field != Applied.*Field);
	};
	RefreshDeferred(MonitorRow.Get(), &FASSettingsValues::MonitorIndex);
	RefreshDeferred(WindowModeRow.Get(), &FASSettingsValues::WindowModeIndex);
	RefreshDeferred(ResolutionRow.Get(), &FASSettingsValues::ResolutionIndex);
	RefreshDeferred(MaxFPSRow.Get(), &FASSettingsValues::MaxFPSIndex);
	if (VSyncRow)
	{
		VSyncRow->SetIsOn(Values.VSyncState == ECheckBoxState::Checked);
		VSyncRow->SetChangedMarkerVisible(Values.VSyncState != Applied.VSyncState);
	}
	RefreshDeferred(QualityRow.Get(), &FASSettingsValues::OverallQualityIndex);
	if (QualityRow)
	{
		if (Values.OverallQualityIndex == INDEX_NONE) QualityRow->SetDescription(FViewModel::GetCustomQualityDescription());
		else QualityRow->ResetDescription();
	}
	const auto QualityRows = GetIndividualQualityRows();
	for (int32 Index = 0; Index < QualityRows.Num(); ++Index)
	{
		RefreshDeferred(QualityRows[Index], IndividualQualitySettings[Index].Value);
	}

	const auto RefreshSlider = [](UASSettingSliderRow* Row, float Value, const FText& Text)
	{
		if (Row) Row->SetValue(Value, Text);
	};
	RefreshSlider(BrightnessRow, Values.Brightness, SettingsViewModel->GetBrightnessText());
	RefreshSlider(MasterVolumeRow, Values.MasterVolume, SettingsViewModel->GetMasterVolumeText());
	RefreshSlider(BGMVolumeRow, Values.BGMVolume, SettingsViewModel->GetBGMVolumeText());
	RefreshSlider(SFXVolumeRow, Values.SFXVolume, SettingsViewModel->GetSFXVolumeText());
	RefreshSlider(AmbientVolumeRow, Values.AmbientVolume, SettingsViewModel->GetAmbientVolumeText());
	RefreshSlider(CameraScrollSpeedRow, Values.CameraScrollSpeed, SettingsViewModel->GetCameraScrollSpeedText());
	if (MuteWhenUnfocusedRow) MuteWhenUnfocusedRow->SetIsOn(Values.MuteWhenUnfocusedState == ECheckBoxState::Checked);
	if (WalkToCastRow) WalkToCastRow->SetIsOn(Values.WalkToCastState == ECheckBoxState::Checked);
	if (RightClickAttackRow) RightClickAttackRow->SetIsOn(Values.RightClickAttackState == ECheckBoxState::Checked);
	if (DamageNumberModeRow) DamageNumberModeRow->SetSelectedIndex(static_cast<int32>(Values.DamageNumberMode));
	if (SmartCastRow)
	{
		SmartCastRow->SetSelectedIndex(Values.SmartCastIndex);
		SmartCastRow->SetDescription(FViewModel::GetSmartCastDescription(Values.SmartCastIndex));
	}
	RefreshTabs();
	RefreshFooter();
	RefreshConfirmPanel();
	if (HasInfoPanel()) RefreshInfoPanel();
	RefreshRowResets();
}

void UASSettingsWidget::RefreshRowResets()
{
	if (!bHasRowResets) return;
	const FASSettingsValues& Values = SettingsViewModel->GetSettingsValues();
	const FASSettingsValues Defaults = GetAvailableDefaults(ResolveDefaultResolutionIndex(false));
	VisitSettingRows([this, &Values, &Defaults](EASSettingsTab, UASSettingRowWidget* Row, auto Field)
	{
		if (!Row || !Row->HasResetButton()) return;
		const auto DefaultValue = Defaults.*Field;
		bool bChanged;
		if constexpr (std::is_same_v<decltype(DefaultValue), const float>)
		{
			bChanged = !FMath::IsNearlyEqual(Values.*Field, DefaultValue);
		}
		else if constexpr (std::is_same_v<decltype(DefaultValue), const int32>)
		{
			const bool bHasDefault = DefaultValue != INDEX_NONE ||
				(Row == ResolutionRow.Get() && DefaultResolution.X > 0 && DefaultResolution.Y > 0);
			bChanged = bHasDefault && Values.*Field != DefaultValue;
		}
		else bChanged = Values.*Field != DefaultValue;
		Row->SetResetEnabled(bChanged);
	});
}

void UASSettingsWidget::FocusSettingRow(UASSettingRowWidget* Row)
{
	if (!SettingsViewModel || !InfoTab.IsSet() || InfoTab.GetValue() != SettingsViewModel->GetActiveTab() || IsConfirmActive()) return;
	InfoRow = Row;
	InfoKeyRow.Reset();
	RefreshInfoPanel();
}

bool UASSettingsWidget::HasInfoPanel() const
{
	return InfoTitleText || InfoDescriptionText || InfoNoteText;
}

void UASSettingsWidget::FocusKeyRow(UASKeyBindingRowWidget* Row)
{
	if (!SettingsViewModel || SettingsViewModel->GetActiveTab() != EASSettingsTab::KeyBindings || IsConfirmActive()) return;
	InfoRow.Reset();
	InfoKeyRow = Row;
	RefreshInfoPanel();
}

void UASSettingsWidget::RefreshInfoPanel()
{
	const EASSettingsTab Active = SettingsViewModel->GetActiveTab();
	if (!InfoTab.IsSet() || InfoTab.GetValue() != Active)
	{
		InfoTab = Active;
		InfoRow.Reset();
		InfoKeyRow.Reset();
		VisitSettingRows([this, Active](EASSettingsTab Tab, UASSettingRowWidget* Row, auto)
		{
			if (Tab == Active && Row && !InfoRow.IsValid()) InfoRow = Row;
		});
	}
	if (Active == EASSettingsTab::KeyBindings && KeyBindingsPanel && !InfoKeyRow.IsValid())
	{
		InfoKeyRow = KeyBindingsPanel->GetFirstKeyRow();
	}
	const UASSettingRowWidget* Row = InfoRow.Get();
	const UASKeyBindingRowWidget* KeyRow = InfoKeyRow.Get();
	const FText Title = Row ? Row->GetRowLabel() : (KeyRow ? KeyRow->GetActionLabel() : FText::GetEmpty());
	const FText Description = Active == EASSettingsTab::KeyBindings
		? NSLOCTEXT("ASSettings", "KeyBindingInfo", "키를 바꾸면 바로 저장됩니다. 버튼을 누른 뒤 새 키를 입력하세요.")
		: (Row ? Row->GetRowDescription() : FText::GetEmpty());
	if (InfoTitleText) InfoTitleText->SetText(Title);
	if (InfoDescriptionText) InfoDescriptionText->SetText(Description);
	if (InfoNoteText)
	{
		const bool bShowNote = Active == EASSettingsTab::Display || Active == EASSettingsTab::Graphics;
		InfoNoteText->SetVisibility(bShowNote ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bShowNote) InfoNoteText->SetText(FViewModel::GetFooterHint(Active));
	}
}

void UASSettingsWidget::RefreshFooter()
{
	const bool bPending = SettingsViewModel->HasPendingChanges();
	if (ApplyButton && HasSettingRows()) ApplyButton->SetIsEnabled(bPending && !IsConfirmActive());
	if (ApplyButtonText) ApplyButtonText->SetColorAndOpacity(bPending && !IsConfirmActive() ? ApplyTextColor : DisabledApplyTextColor);
	if (PendingIndicator) PendingIndicator->SetVisibility(bPending ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (FooterHintText)
	{
		FooterHintText->SetText(SettingsViewModel->GetFooterHintText());
		FooterHintText->SetVisibility(bPending ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	if (ResetTabButton) ResetTabButton->SetIsEnabled(SettingsViewModel->CanResetActiveTab());
}

void UASSettingsWidget::RefreshConfirmPanel()
{
	if (!ConfirmPanel) return;
	const EASSettingsConfirm Confirm = SettingsViewModel->GetActiveConfirm();
	const bool bJustOpened = Confirm != EASSettingsConfirm::None && !ConfirmPanel->IsVisible();
	ConfirmPanel->SetVisibility(Confirm == EASSettingsConfirm::None ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
	if (Confirm == EASSettingsConfirm::None) return;

	const auto& Text = FViewModel::GetConfirmText(Confirm);
	if (ConfirmTitleText) ConfirmTitleText->SetText(Text.Title);
	if (ConfirmBodyText) ConfirmBodyText->SetText(Text.Body);
	if (ConfirmPrimaryText) ConfirmPrimaryText->SetText(Text.Primary);
	if (ConfirmSecondaryText) ConfirmSecondaryText->SetText(Text.Secondary);
	const bool bHasSecondaryAction = Confirm == EASSettingsConfirm::UnsavedClose;
	if (ConfirmSecondaryButton)
	{
		ConfirmSecondaryButton->SetVisibility(bHasSecondaryAction ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (ConfirmSecondaryText)
	{
		ConfirmSecondaryText->SetVisibility(bHasSecondaryAction ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bJustOpened)
	{
		UButton* FocusButton = ConfirmPrimaryButton ? ConfirmPrimaryButton.Get() : ConfirmCancelButton.Get();
		if (FocusButton) FocusButton->SetKeyboardFocus();
	}
}

void UASSettingsWidget::UpdateDraft(TFunctionRef<void(FASSettingsValues&)> Update)
{
	if (bUpdatingUI || !SettingsViewModel || IsConfirmActive()) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	Update(Values);
	SettingsViewModel->RefreshValues(Values);
}

void UASSettingsWidget::CaptureSettingsValues()
{
	if (bUpdatingUI || !SettingsViewModel) return;
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	if (WindowModeComboBox) Values.WindowModeIndex = WindowModeComboBox->GetSelectedIndex();
	if (ResolutionComboBox) Values.ResolutionIndex = ResolutionComboBox->GetSelectedIndex();
	if (MaxFPSComboBox) Values.MaxFPSIndex = MaxFPSComboBox->GetSelectedIndex();
	if (QualityComboBox) Values.OverallQualityIndex = QualityComboBox->GetSelectedIndex();
	if (ShadowQualityComboBox) Values.ShadowQualityIndex = ShadowQualityComboBox->GetSelectedIndex();
	if (TextureQualityComboBox) Values.TextureQualityIndex = TextureQualityComboBox->GetSelectedIndex();
	if (EffectsQualityComboBox) Values.EffectsQualityIndex = EffectsQualityComboBox->GetSelectedIndex();
	if (AntiAliasingQualityComboBox) Values.AntiAliasingQualityIndex = AntiAliasingQualityComboBox->GetSelectedIndex();
	if (GlobalIlluminationQualityComboBox) Values.GlobalIlluminationQualityIndex = GlobalIlluminationQualityComboBox->GetSelectedIndex();
	if (ReflectionQualityComboBox) Values.ReflectionQualityIndex = ReflectionQualityComboBox->GetSelectedIndex();
	if (SmartCastComboBox) Values.SmartCastIndex = SmartCastComboBox->GetSelectedIndex();
	if (MonitorComboBox) Values.MonitorIndex = MonitorComboBox->GetSelectedIndex();
	if (VSyncCheckBox) Values.VSyncState = VSyncCheckBox->GetCheckedState();
	if (RightClickAttackCheckBox) Values.RightClickAttackState = RightClickAttackCheckBox->GetCheckedState();
	if (MasterVolumeSlider) Values.MasterVolume = MasterVolumeSlider->GetValue();
	if (BGMVolumeSlider) Values.BGMVolume = BGMVolumeSlider->GetValue();
	if (SFXVolumeSlider) Values.SFXVolume = SFXVolumeSlider->GetValue();
	if (AmbientVolumeSlider) Values.AmbientVolume = AmbientVolumeSlider->GetValue();
	if (CameraScrollSpeedSlider) Values.CameraScrollSpeed = CameraScrollSpeedSlider->GetValue();
	if (BrightnessSlider) Values.Brightness = BrightnessSlider->GetValue();
	if (MuteWhenUnfocusedCheckBox) Values.MuteWhenUnfocusedState = MuteWhenUnfocusedCheckBox->GetCheckedState();
	if (WalkToCastCheckBox) Values.WalkToCastState = WalkToCastCheckBox->GetCheckedState();
	TGuardValue<bool> Updating(bUpdatingUI, true);
	SettingsViewModel->RefreshValues(Values);
	RefreshLegacyDisplay();
}

void UASSettingsWidget::RefreshLegacyDisplay()
{
	if (!SettingsViewModel) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	const FASSettingsValues& Values = SettingsViewModel->GetSettingsValues();
	// 화면 스크롤 속도 줄은 WBP 의 뷰모델 바인딩(View Bindings)에 들어 있지 않으므로, 바인딩을 쓰는 패널에서도 여기서 채운다.
	if (CameraScrollSpeedSlider) CameraScrollSpeedSlider->SetValue(Values.CameraScrollSpeed);
	if (CameraScrollSpeedPercentage) CameraScrollSpeedPercentage->SetText(SettingsViewModel->GetCameraScrollSpeedText());
	if (BrightnessSlider) BrightnessSlider->SetValue(Values.Brightness);
	if (BrightnessPercentage) BrightnessPercentage->SetText(SettingsViewModel->GetBrightnessText());
	if (MuteWhenUnfocusedCheckBox) MuteWhenUnfocusedCheckBox->SetCheckedState(Values.MuteWhenUnfocusedState);
	if (WalkToCastCheckBox) WalkToCastCheckBox->SetCheckedState(Values.WalkToCastState);
	// 모니터 줄도 WBP 뷰모델 바인딩에 들어 있지 않으므로 밝기처럼 여기서 채운다.
	if (MonitorComboBox) MonitorComboBox->SetSelectedIndex(Values.MonitorIndex);
	if (DamageNumberModeCombo) DamageNumberModeCombo->SetSelectedIndex(static_cast<int32>(Values.DamageNumberMode));
	if (bUseViewModelBindings) return;
	if (WindowModeComboBox) WindowModeComboBox->SetSelectedIndex(Values.WindowModeIndex);
	if (ResolutionComboBox) ResolutionComboBox->SetSelectedIndex(Values.ResolutionIndex);
	if (MaxFPSComboBox) MaxFPSComboBox->SetSelectedIndex(Values.MaxFPSIndex);
	if (QualityComboBox) QualityComboBox->SetSelectedIndex(Values.OverallQualityIndex);
	if (ShadowQualityComboBox) ShadowQualityComboBox->SetSelectedIndex(Values.ShadowQualityIndex);
	if (TextureQualityComboBox) TextureQualityComboBox->SetSelectedIndex(Values.TextureQualityIndex);
	if (EffectsQualityComboBox) EffectsQualityComboBox->SetSelectedIndex(Values.EffectsQualityIndex);
	if (AntiAliasingQualityComboBox) AntiAliasingQualityComboBox->SetSelectedIndex(Values.AntiAliasingQualityIndex);
	if (GlobalIlluminationQualityComboBox) GlobalIlluminationQualityComboBox->SetSelectedIndex(Values.GlobalIlluminationQualityIndex);
	if (ReflectionQualityComboBox) ReflectionQualityComboBox->SetSelectedIndex(Values.ReflectionQualityIndex);
	if (SmartCastComboBox) SmartCastComboBox->SetSelectedIndex(Values.SmartCastIndex);
	if (VSyncCheckBox) VSyncCheckBox->SetCheckedState(Values.VSyncState);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->SetCheckedState(Values.RightClickAttackState);
	if (MasterVolumeSlider) MasterVolumeSlider->SetValue(Values.MasterVolume);
	if (MasterVolumePercentage) MasterVolumePercentage->SetText(SettingsViewModel->GetMasterVolumeText());
	if (BGMVolumeSlider) BGMVolumeSlider->SetValue(Values.BGMVolume);
	if (BGMPercentage) BGMPercentage->SetText(SettingsViewModel->GetBGMVolumeText());
	if (SFXVolumeSlider) SFXVolumeSlider->SetValue(Values.SFXVolume);
	if (SFXVolumePercentage) SFXVolumePercentage->SetText(SettingsViewModel->GetSFXVolumeText());
	if (AmbientVolumeSlider) AmbientVolumeSlider->SetValue(Values.AmbientVolume);
	if (AmbientVolumePercentage) AmbientVolumePercentage->SetText(SettingsViewModel->GetAmbientVolumeText());
	if (SettingsStatusText) SettingsStatusText->SetText(SettingsViewModel->GetStatusText());
}

void UASSettingsWidget::HandleSettingsSelectionChanged(FString Item, ESelectInfo::Type SelectionType)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleDamageNumberModeSelectionChanged(FString Item, ESelectInfo::Type SelectionType)
{
	if (bUpdatingUI || !SettingsViewModel || !DamageNumberModeCombo) return;
	SettingsViewModel->SelectDamageNumberMode(DamageNumberModeCombo->FindOptionIndex(Item));
}

void UASSettingsWidget::HandleCheckStateChanged(bool bChecked)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleOverallQualityChanged(FString Item, ESelectInfo::Type SelectionType)
{
	if (bUpdatingUI || !QualityComboBox || !SettingsViewModel) return;
	CaptureSettingsValues();
	SelectOverallQuality(QualityComboBox->GetSelectedIndex());
}

void UASSettingsWidget::SelectOverallQuality(int32 PresetIndex)
{
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	const bool bValidPreset = Presets.IsValidIndex(PresetIndex);
	if (!bValidPreset && (HasSettingRows() || PresetIndex != Presets.Num())) return;

	UpdateDraft([&Presets, PresetIndex, bValidPreset](FASSettingsValues& Values)
	{
		Values.OverallQualityIndex = PresetIndex;
		if (bValidPreset) ApplyPresetToValues(Presets[PresetIndex], Values);
	});
	RefreshLegacyDisplay();
}

int32 UASSettingsWidget::GetSteppedPresetIndex(const FASSettingsValues& Values, int32 Direction, int32 PresetCount)
{
	if (PresetCount <= 0) return INDEX_NONE;
	int32 Sum = 0;
	for (const FQualitySetting& Quality : IndividualQualitySettings)
	{
		Sum += FMath::Clamp(Values.*Quality.Value, 0, UASGraphicsPresetSettings::MaxPlayerQualityLevel);
	}
	const int32 Nearest = FMath::RoundToInt(static_cast<float>(Sum) / UE_ARRAY_COUNT(IndividualQualitySettings));
	return FMath::Clamp(Nearest + FMath::Sign(Direction), 0, PresetCount - 1);
}

void UASSettingsWidget::StepFromCustomQuality(int32 Direction)
{
	if (SettingsViewModel && SettingsViewModel->GetSettingsValues().OverallQualityIndex == INDEX_NONE)
	{
		SelectOverallQuality(GetSteppedPresetIndex(SettingsViewModel->GetSettingsValues(), Direction,
			GetDefault<UASGraphicsPresetSettings>()->Presets.Num()));
	}
}

void UASSettingsWidget::HandleIndividualQualityChanged(FString Item, ESelectInfo::Type SelectionType)
{
	if (bUpdatingUI || !SettingsViewModel) return;
	CaptureSettingsValues();
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	Values.OverallQualityIndex = UASGraphicsPresetSettings::FindMatchingPreset(Presets, MakePresetFromValues(Values));
	if (Values.OverallQualityIndex == INDEX_NONE) Values.OverallQualityIndex = Presets.Num();
	TGuardValue<bool> Updating(bUpdatingUI, true);
	SettingsViewModel->RefreshValues(Values);
	RefreshLegacyDisplay();
}

void UASSettingsWidget::SelectIndividualQuality(FQualityValue Field, int32 Index)
{
	if (Index < 0 || Index > UASGraphicsPresetSettings::MaxPlayerQualityLevel) return;
	UpdateDraft([Field, Index](FASSettingsValues& Values)
	{
		Values.*Field = Index;
		Values.OverallQualityIndex = UASGraphicsPresetSettings::FindMatchingPreset(
			GetDefault<UASGraphicsPresetSettings>()->Presets, MakePresetFromValues(Values));
	});
}

void UASSettingsWidget::HandleVolumeChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleBGMVolumeChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleSFXVolumeChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleAmbientVolumeChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleCameraScrollSpeedChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleBrightnessChanged(const float Value)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleDisplayTab() { ShowTab(EASSettingsTab::Display); }
void UASSettingsWidget::HandleAudioTab() { ShowTab(EASSettingsTab::Audio); }
void UASSettingsWidget::HandleControlsTab() { ShowTab(EASSettingsTab::Gameplay); }
void UASSettingsWidget::HandleKeyBindingsTab() { ShowTab(EASSettingsTab::KeyBindings); }

void UASSettingsWidget::ShowTab(EASSettingsTab Tab)
{
	if (SettingsViewModel && !IsConfirmActive()) SettingsViewModel->SetActiveTab(Tab);
}

void UASSettingsWidget::RefreshTabs()
{
	const EASSettingsTab Active = SettingsViewModel->GetActiveTab();
	const int32 ActiveIndex = static_cast<int32>(Active);
	const int32 LegacyIndex = GetLegacyTabIndex(Active);
	const auto Tabs = GetTabButtons();
	if (SettingsTabSwitcher)
	{
		const int32 NumPages = SettingsTabSwitcher->GetNumWidgets();
		const int32 Page = NumPages < Tabs.Num() ? LegacyIndex : ActiveIndex;
		if (Page < NumPages) SettingsTabSwitcher->SetActiveWidgetIndex(Page);
	}
	for (int32 Index = 0; Index < Tabs.Num(); ++Index)
	{
		if (Tabs[Index]) Tabs[Index]->SetSelected(Index == ActiveIndex);
	}

	// 현재 탭 버튼은 비활성화해서 Designer의 Disabled 스타일이 선택 표시가 되게 한다.
	const TArray<UButton*> Buttons = { DisplayTabButton.Get(), AudioTabButton.Get(), ControlsTabButton.Get(), KeyBindingsTabButton.Get() };
	for (int32 Index = 0; Index < Buttons.Num(); ++Index)
	{
		if (Buttons[Index]) Buttons[Index]->SetIsEnabled(Index != LegacyIndex);
	}
}

void UASSettingsWidget::SetStatusText(const FText& Text)
{
	if (!SettingsViewModel) return;
	SettingsViewModel->SetStatusText(Text);
	if (!bUseViewModelBindings && SettingsStatusText) SettingsStatusText->SetText(Text);
}

void UASSettingsWidget::ApplyGameSettings()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings || !SettingsViewModel || IsConfirmActive() || (VideoConfirmation && VideoConfirmation->IsInViewport()))
	{
		bCloseAfterApply = false;
		return;
	}
	const bool bLegacyPanel = !HasSettingRows();
	if (bLegacyPanel) CaptureSettingsValues();
	const FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	const FIntPoint PreviousResolution = GetCurrentResolution(*Settings);
	const EWindowMode::Type PreviousMode = Settings->GetFullscreenMode();
	// 모니터가 둘 이상일 때만 옮긴다. 선택이 현재 모니터와 같으면 창 위치를 건드리지 않는다.
	const bool bMonitorChanged = (MonitorComboBox || MonitorRow) && Monitors.Num() > 1 && Monitors.IsValidIndex(Values.MonitorIndex)
		&& Values.MonitorIndex != FindCurrentMonitorIndex(Settings);
	// With no saved resolution, preserve the visible viewport size as the revert target.
	if (Settings->GetScreenResolution() != PreviousResolution) Settings->SetScreenResolution(PreviousResolution);
	Settings->ConfirmVideoMode();
	if ((WindowModeComboBox || WindowModeRow) && FViewModel::GetWindowModeOptions().IsValidIndex(Values.WindowModeIndex))
	{
		Settings->SetFullscreenMode(static_cast<EWindowMode::Type>(Values.WindowModeIndex));
	}
	if ((ResolutionComboBox || ResolutionRow) && Resolutions.IsValidIndex(Values.ResolutionIndex)) Settings->SetScreenResolution(Resolutions[Values.ResolutionIndex]);
	if ((MaxFPSComboBox || MaxFPSRow) && FrameRates.IsValidIndex(Values.MaxFPSIndex)) Settings->SetFrameRateLimit(FrameRates[Values.MaxFPSIndex]);
	// 프리셋을 골랐으면 설정 화면에 없는 그룹(뷰 거리·후처리·셰이딩·폴리지)도 프리셋의 평균 단계로 맞춘다.
	// 아래 개별 항목이 그 위에 덮어써지므로 화면에 보이는 6개는 프리셋 값 그대로다. 사용자 지정이면 건드리지 않는다.
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	if (Presets.IsValidIndex(Values.OverallQualityIndex))
	{
		const FASGraphicsPreset Preset = UASGraphicsPresetSettings::ClampPreset(Presets[Values.OverallQualityIndex]);
		const int32 Sum = Preset.Shadow + Preset.Texture + Preset.Effects + Preset.AntiAliasing + Preset.GlobalIllumination + Preset.Reflection;
		Settings->SetOverallScalabilityLevel(FMath::Clamp(
			FMath::RoundToInt(static_cast<float>(Sum) / UE_ARRAY_COUNT(IndividualQualitySettings)), 0, UASGraphicsPresetSettings::MaxPlayerQualityLevel));
	}
	Settings->SetShadowQuality(ReadQuality(Values.ShadowQualityIndex, Settings->GetShadowQuality()));
	Settings->SetTextureQuality(ReadQuality(Values.TextureQualityIndex, Settings->GetTextureQuality()));
	Settings->SetVisualEffectQuality(ReadQuality(Values.EffectsQualityIndex, Settings->GetVisualEffectQuality()));
	Settings->SetAntiAliasingQuality(ReadQuality(Values.AntiAliasingQualityIndex, Settings->GetAntiAliasingQuality()));
	Settings->SetGlobalIlluminationQuality(ReadQuality(Values.GlobalIlluminationQualityIndex, Settings->GetGlobalIlluminationQuality()));
	Settings->SetReflectionQuality(ReadQuality(Values.ReflectionQualityIndex, Settings->GetReflectionQuality()));
	if (VSyncCheckBox || VSyncRow) Settings->SetVSyncEnabled(Values.VSyncState == ECheckBoxState::Checked);
	if (bMonitorChanged)
	{
		const FPlatformRect& Rect = Monitors[Values.MonitorIndex].DisplayRect;
		const int32 Inset = Settings->GetFullscreenMode() == EWindowMode::Windowed ? WindowedMonitorInset : 0;
		Settings->SetWindowPosition(Rect.Left + Inset, Rect.Top + Inset);
	}
	ReleaseCinematicConsoleOverrides();
	Settings->ApplySettings(false);
	if (bMonitorChanged || PreviousResolution != Settings->GetScreenResolution() || PreviousMode != Settings->GetFullscreenMode())
	{
		ULocalPlayer* Local = GetOwningLocalPlayer();
		UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
		VideoConfirmation = UI ? CreateWidget<UASVideoModeConfirmationWidget>(GetOwningPlayer()) : nullptr;
		if (VideoConfirmation)
		{
			VideoConfirmation->SetSettingsOwner(this);
			if (UI->ShowScreen(TEXT("VideoModeConfirmation"), VideoConfirmation, 300) == VideoConfirmation.Get())
			{
				VideoConfirmation->OnClosed.BindUObject(this, &ThisClass::HandleVideoConfirmationClosed);
			}
			else VideoConfirmation = nullptr;
		}
		if (!VideoConfirmation)
		{
			Settings->RevertVideoMode();
			Settings->ApplyResolutionSettings(false);
		}
	}
	Settings->SaveSettings();
	if (bLegacyPanel)
	{
		if (UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
		{
			if (SmartCastComboBox && Values.SmartCastIndex >= 0) Skills->SetCastMode(static_cast<EASSkillCastMode>(Values.SmartCastIndex));
			if (WalkToCastCheckBox) Skills->SetWalkToCastWhenOutOfRange(Values.WalkToCastState == ECheckBoxState::Checked);
		}
		if (UASLocalSettingsSubsystem* Local = GetLocalSettings())
		{
			if (MasterVolumeSlider) Local->SetMasterVolume(Values.MasterVolume);
			if (BGMVolumeSlider) Local->SetBGMVolume(Values.BGMVolume);
			if (SFXVolumeSlider) Local->SetSFXVolume(Values.SFXVolume);
			if (AmbientVolumeSlider) Local->SetAmbientVolume(Values.AmbientVolume);
			if (RightClickAttackCheckBox) Local->SetRightClickAttackEnabled((Values.RightClickAttackState == ECheckBoxState::Checked));
			if (DamageNumberModeCombo) SettingsViewModel->ApplyDamageNumberMode(*Local);
			if (CameraScrollSpeedSlider) Local->SetCameraScrollSpeed(Values.CameraScrollSpeed);
			if (BrightnessSlider) Local->SetBrightness(Values.Brightness);
			if (MuteWhenUnfocusedCheckBox) Local->SetMuteWhenUnfocused(Values.MuteWhenUnfocusedState == ECheckBoxState::Checked);
		}
	}
	RefreshSettings();
	SetStatusText(FViewModel::GetSettingsAppliedText());
	if (bCloseAfterApply && (!VideoConfirmation || !VideoConfirmation->IsInViewport()))
	{
		bCloseAfterApply = false;
		CloseSettings();
	}
}

void UASSettingsWidget::HandleVideoConfirmationClosed()
{
	VideoConfirmation = nullptr;
	if (bCloseAfterApply)
	{
		bCloseAfterApply = false;
		CloseSettings();
	}
	else RefreshSettings();
}

void UASSettingsWidget::OpenKeyBindings()
{
	if (IsConfirmActive()) return;
	if (!KeyMappingContext)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Settings] Set KeyMappingContext on the settings widget."));
		SetStatusText(FViewModel::GetMissingKeyMappingText());
		return;
	}
	if (KeyBindingsPanel)
	{
		KeyBindingsPanel->SetMappingContext(KeyMappingContext);
		ShowTab(EASSettingsTab::KeyBindings);
		return;
	}
	ULocalPlayer* Local = GetOwningLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	if (!KeyBindingsWidget)
	{
		const TSubclassOf<UASKeyBindingsWidget> Class = GetDefault<UASFrontendSettings>()->KeyBindingsWidgetClass.LoadSynchronous();
		if (!Class)
		{
			UE_LOG(LogTemp, Warning, TEXT("[Settings] Set Frontend > KeyBindingsWidgetClass or add KeyBindingsPanel to the settings widget."));
			SetStatusText(FViewModel::GetMissingKeyBindingsWidgetText());
			return;
		}
		KeyBindingsWidget = CreateWidget<UASKeyBindingsWidget>(GetOwningPlayer(), Class);
	}
	if (!KeyBindingsWidget) return;
	KeyBindingsWidget->SetMappingContext(KeyMappingContext);
	UI->ShowScreen(TEXT("KeyBindings"), KeyBindingsWidget, 100);
}
