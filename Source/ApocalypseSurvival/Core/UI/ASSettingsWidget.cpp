#include "Core/UI/ASSettingsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASDisplayDefaultsSettings.h"
#include "Core/Settings/ASGraphicsPresetSettings.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASKeyBindingsWidget.h"
#include "Core/UI/ASVideoModeConfirmationWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Widgets/SWindow.h"
#include "GameFramework/GameUserSettings.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"

namespace
{
	/**
	 * 품질 콤보박스 항목을 채운다. 인덱스는 엔진 스케일러빌리티 단계(0~4)와 같다.
	 * bLowestIsOff 가 true 면 0단계 이름을 "끄기"로 한다(그림자·안티앨리어싱·전역 조명·반사: BaseScalability 0단계가 꺼짐).
	 */
	void FillQualityOptions(UComboBoxString* Combo, const bool bAllowCustom, const bool bLowestIsOff = false)
	{
		if (!Combo) return;
		Combo->ClearOptions();
		Combo->AddOption(bLowestIsOff ? TEXT("끄기") : TEXT("낮음"));
		for (const TCHAR* Label : { TEXT("중간"), TEXT("높음"), TEXT("매우 높음"), TEXT("시네마틱") }) Combo->AddOption(Label);
		if (bAllowCustom) Combo->AddOption(TEXT("사용자 지정"));
	}

	int32 ReadQuality(const int32 Index, const int32 Current)
	{
		return Index >= 0 && Index <= 4 ? Index : Current;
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
#if !UE_BUILD_SHIPPING
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	const UASLocalSettingsSubsystem* LocalSettings = LocalPlayer ? LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	if (!LocalSettings || !WidgetTree) return;

	// Insert before the settings page builds its Slate tree.
	UWidget* Row = RightClickAttackCheckBox ? static_cast<UWidget*>(RightClickAttackCheckBox.Get()) : VSyncCheckBox.Get();
	for (; Row; Row = Row->GetParent())
	{
		UVerticalBox* Layout = Cast<UVerticalBox>(Row->GetParent());
		if (!Layout) continue;

		UCheckBox* CheckBox = WidgetTree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("DeveloperModeCheckBox"));
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(NSLOCTEXT("ASDeveloperMode", "Title", "개발자 모드"));
		CheckBox->SetContent(Label);
		CheckBox->SetIsChecked(LocalSettings->IsDeveloperModeEnabled());
		CheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleDeveloperModeChanged);
		const int32 Index = Layout->GetChildIndex(Row) + 1;
		CastChecked<UVerticalBoxSlot>(Layout->InsertChildAt(Index, CheckBox))->SetPadding(FMargin(0.0f, 4.0f));
		break;
	}
#endif
}

void UASSettingsWidget::HandleDeveloperModeChanged(bool bChecked)
{
	if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* LocalSettings = LocalPlayer->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			LocalSettings->SetDeveloperModeEnabled(bChecked);
		}
	}
}

void UASSettingsWidget::NativeConstruct()
{
	if (!SettingsViewModel) SettingsViewModel = NewObject<UASSettingsViewModel>(this);
	Super::NativeConstruct();
	if (ApplyButton) ApplyButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ApplyGameSettings);
	if (KeyBindingsButton) KeyBindingsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenKeyBindings);
	if (BackButton) BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleBackRequested);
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
	RefreshSettings();
	ShowTab(0);
}

void UASSettingsWidget::NativeDestruct()
{
	if (VideoConfirmation) VideoConfirmation->RemoveFromParent();
	if (ApplyButton) ApplyButton->OnClicked.RemoveDynamic(this, &ThisClass::ApplyGameSettings);
	if (KeyBindingsButton) KeyBindingsButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenKeyBindings);
	if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleBackRequested);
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
	RefreshSettings();
	CloseKeyBindings();
	OnBackRequested.ExecuteIfBound();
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

void UASSettingsWidget::PopulateOptions()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings) return;
	if (WindowModeComboBox)
	{
		WindowModeComboBox->ClearOptions();
		for (const TCHAR* Label : { TEXT("전체 화면"), TEXT("테두리 없는 창"), TEXT("창 모드") }) WindowModeComboBox->AddOption(Label);
	}
	FDisplayMetrics Metrics;
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().GetDisplayMetrics(Metrics);
	Monitors = Metrics.MonitorInfo;
	if (MonitorComboBox)
	{
		MonitorComboBox->ClearOptions();
		for (int32 Index = 0; Index < Monitors.Num(); ++Index) MonitorComboBox->AddOption(UASLocalSettingsSubsystem::MakeMonitorLabel(Monitors[Index], Index));
		MonitorComboBox->SetIsEnabled(Monitors.Num() > 1);
	}
	Resolutions = UASDisplayDefaultsSettings::BuildResolutionList(
		GetDefault<UASDisplayDefaultsSettings>()->ResolutionOptions, Settings->GetScreenResolution());
	if (ResolutionComboBox)
	{
		ResolutionComboBox->ClearOptions();
		for (const FIntPoint& Resolution : Resolutions) ResolutionComboBox->AddOption(FString::Printf(TEXT("%d x %d"), Resolution.X, Resolution.Y));
	}
	FrameRates = { 30.0f, 60.0f, 90.0f, 120.0f, 144.0f, 165.0f, 240.0f };
	if (Settings->GetFrameRateLimit() > 0.0f) FrameRates.AddUnique(Settings->GetFrameRateLimit());
	FrameRates.Sort();
	FrameRates.Add(0.0f);
	if (MaxFPSComboBox)
	{
		MaxFPSComboBox->ClearOptions();
		for (const float Rate : FrameRates) MaxFPSComboBox->AddOption(Rate == 0.0f ? TEXT("제한 없음") : FString::Printf(TEXT("%g FPS"), Rate));
	}
	if (QualityComboBox)
	{
		QualityComboBox->ClearOptions();
		for (const FASGraphicsPreset& Preset : GetDefault<UASGraphicsPresetSettings>()->Presets)
			QualityComboBox->AddOption(Preset.DisplayName.ToString());
		QualityComboBox->AddOption(TEXT("사용자 지정"));
	}
	FillQualityOptions(ShadowQualityComboBox, false, true);
	FillQualityOptions(TextureQualityComboBox, false);
	FillQualityOptions(EffectsQualityComboBox, false);
	FillQualityOptions(AntiAliasingQualityComboBox, false, true);
	FillQualityOptions(GlobalIlluminationQualityComboBox, false, true);
	FillQualityOptions(ReflectionQualityComboBox, false, true);
	if (SmartCastComboBox)
	{
		SmartCastComboBox->ClearOptions();
		for (const TCHAR* Label : { TEXT("즉시 시전"), TEXT("범위 표시 후 키를 놓으면 시전"), TEXT("일반 시전") }) SmartCastComboBox->AddOption(Label);
	}
	if (DamageNumberModeCombo)
	{
		DamageNumberModeCombo->ClearOptions();
		for (const FText& Label : UASSettingsViewModel::GetDamageNumberModeOptions())
		{
			DamageNumberModeCombo->AddOption(Label.ToString());
		}
	}
}

void UASSettingsWidget::RefreshSettings()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings || !SettingsViewModel) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	PopulateOptions();
	FASSettingsValues Values;
	Values.WindowModeIndex = static_cast<int32>(Settings->GetFullscreenMode());
	Values.ResolutionIndex = Resolutions.IndexOfByKey(Settings->GetScreenResolution());
	Values.MaxFPSIndex = FrameRates.IndexOfByKey(Settings->GetFrameRateLimit());
	Values.MonitorIndex = FindCurrentMonitorIndex(Settings);
	const int32 Overall = Settings->GetOverallScalabilityLevel();
	Values.OverallQualityIndex = Overall >= 0 && Overall <= 4 ? Overall : 5;
	Values.ShadowQualityIndex = Settings->GetShadowQuality();
	Values.TextureQualityIndex = Settings->GetTextureQuality();
	Values.EffectsQualityIndex = Settings->GetVisualEffectQuality();
	Values.AntiAliasingQualityIndex = Settings->GetAntiAliasingQuality();
	Values.GlobalIlluminationQualityIndex = Settings->GetGlobalIlluminationQuality();
	Values.ReflectionQualityIndex = Settings->GetReflectionQuality();
	Values.OverallQualityIndex = UASGraphicsPresetSettings::FindMatchingPreset(
		GetDefault<UASGraphicsPresetSettings>()->Presets, MakePresetFromValues(Values));
	if (Values.OverallQualityIndex == INDEX_NONE) Values.OverallQualityIndex = GetDefault<UASGraphicsPresetSettings>()->Presets.Num();
	Values.VSyncState = Settings->IsVSyncEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	if (const UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
	{
		Values.SmartCastIndex = static_cast<int32>(Skills->GetCastMode());
	}
	if (const ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (const UASLocalSettingsSubsystem* Local = Player->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			Values.MasterVolume = Local->GetMasterVolume();
			Values.BGMVolume = Local->GetBGMVolume();
			Values.SFXVolume = Local->GetSFXVolume();
			Values.AmbientVolume = Local->GetAmbientVolume();
			Values.RightClickAttackState = Local->IsRightClickAttackEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
			Values.DamageNumberMode = Local->GetDamageNumberMode();
			Values.CameraScrollSpeed = Local->GetCameraScrollSpeed();
			Values.Brightness = Local->GetBrightness();
			Values.MuteWhenUnfocusedState = Local->IsMuteWhenUnfocused() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		}
	}
	if (const UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
	{
		Values.WalkToCastState = Skills->GetWalkToCastWhenOutOfRange() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
	}
	for (USlider* Slider : { MasterVolumeSlider.Get(), BGMVolumeSlider.Get(), SFXVolumeSlider.Get(), AmbientVolumeSlider.Get() })
	{
		if (Slider) { Slider->SetMinValue(0.0f); Slider->SetMaxValue(1.0f); }
	}
	if (CameraScrollSpeedSlider)
	{
		CameraScrollSpeedSlider->SetMinValue(UASLocalSettingsSubsystem::MinCameraScrollSpeed);
		CameraScrollSpeedSlider->SetMaxValue(UASLocalSettingsSubsystem::MaxCameraScrollSpeed);
		CameraScrollSpeedSlider->SetStepSize(0.05f);
	}
	if (BrightnessSlider)
	{
		BrightnessSlider->SetMinValue(UASLocalSettingsSubsystem::MinBrightness);
		BrightnessSlider->SetMaxValue(UASLocalSettingsSubsystem::MaxBrightness);
		BrightnessSlider->SetStepSize(0.05f);
	}
	SettingsViewModel->RefreshValues(Values, true);
	RefreshLegacyDisplay();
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
	const int32 PresetIndex = QualityComboBox->GetSelectedIndex();
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	if (!Presets.IsValidIndex(PresetIndex) && PresetIndex != Presets.Num()) return;
	CaptureSettingsValues();
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	Values.OverallQualityIndex = PresetIndex;
	if (Presets.IsValidIndex(PresetIndex)) ApplyPresetToValues(Presets[PresetIndex], Values);
	TGuardValue<bool> Updating(bUpdatingUI, true);
	SettingsViewModel->RefreshValues(Values);
	RefreshLegacyDisplay();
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

void UASSettingsWidget::HandleDisplayTab() { ShowTab(0); }
void UASSettingsWidget::HandleAudioTab() { ShowTab(1); }
void UASSettingsWidget::HandleControlsTab() { ShowTab(2); }
void UASSettingsWidget::HandleKeyBindingsTab() { ShowTab(3); }

void UASSettingsWidget::ShowTab(const int32 TabIndex)
{
	if (!SettingsViewModel) return;
	SettingsViewModel->SetActiveTab(TabIndex);
	const int32 Active = SettingsViewModel->GetActiveTab();
	if (SettingsTabSwitcher && Active < SettingsTabSwitcher->GetNumWidgets()) SettingsTabSwitcher->SetActiveWidgetIndex(Active);
	// 현재 탭 버튼은 비활성화해서 Designer의 Disabled 스타일이 선택 표시가 되게 한다.
	const TArray<UButton*> Buttons = { DisplayTabButton.Get(), AudioTabButton.Get(), ControlsTabButton.Get(), KeyBindingsTabButton.Get() };
	for (int32 Index = 0; Index < Buttons.Num(); ++Index)
	{
		if (Buttons[Index]) Buttons[Index]->SetIsEnabled(Index != Active);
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
	if (!Settings || !SettingsViewModel || (VideoConfirmation && VideoConfirmation->IsInViewport())) return;
	CaptureSettingsValues();
	const FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	const FIntPoint PreviousResolution = Settings->GetScreenResolution();
	const EWindowMode::Type PreviousMode = Settings->GetFullscreenMode();
	// 모니터가 둘 이상일 때만 옮긴다. 선택이 현재 모니터와 같으면 창 위치를 건드리지 않는다.
	const bool bMonitorChanged = MonitorComboBox && Monitors.Num() > 1 && Monitors.IsValidIndex(Values.MonitorIndex)
		&& Values.MonitorIndex != FindCurrentMonitorIndex(Settings);
	Settings->ConfirmVideoMode();
	if (WindowModeComboBox && Values.WindowModeIndex >= 0)
	{
		Settings->SetFullscreenMode(static_cast<EWindowMode::Type>(Values.WindowModeIndex));
	}
	if (ResolutionComboBox && Resolutions.IsValidIndex(Values.ResolutionIndex)) Settings->SetScreenResolution(Resolutions[Values.ResolutionIndex]);
	if (MaxFPSComboBox && FrameRates.IsValidIndex(Values.MaxFPSIndex)) Settings->SetFrameRateLimit(FrameRates[Values.MaxFPSIndex]);
	// 프리셋을 골랐으면 설정 화면에 없는 그룹(뷰 거리·후처리·셰이딩·폴리지)도 프리셋의 평균 단계로 맞춘다.
	// 아래 개별 항목이 그 위에 덮어써지므로 화면에 보이는 6개는 프리셋 값 그대로다. 사용자 지정이면 건드리지 않는다.
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	if (Presets.IsValidIndex(Values.OverallQualityIndex))
	{
		const FASGraphicsPreset Preset = UASGraphicsPresetSettings::ClampPreset(Presets[Values.OverallQualityIndex]);
		const int32 Sum = Preset.Shadow + Preset.Texture + Preset.Effects + Preset.AntiAliasing + Preset.GlobalIllumination + Preset.Reflection;
		Settings->SetOverallScalabilityLevel(FMath::Clamp(FMath::RoundToInt(Sum / 6.0f), 0, 4));
	}
	Settings->SetShadowQuality(ReadQuality(Values.ShadowQualityIndex, Settings->GetShadowQuality()));
	Settings->SetTextureQuality(ReadQuality(Values.TextureQualityIndex, Settings->GetTextureQuality()));
	Settings->SetVisualEffectQuality(ReadQuality(Values.EffectsQualityIndex, Settings->GetVisualEffectQuality()));
	Settings->SetAntiAliasingQuality(ReadQuality(Values.AntiAliasingQualityIndex, Settings->GetAntiAliasingQuality()));
	Settings->SetGlobalIlluminationQuality(ReadQuality(Values.GlobalIlluminationQualityIndex, Settings->GetGlobalIlluminationQuality()));
	Settings->SetReflectionQuality(ReadQuality(Values.ReflectionQualityIndex, Settings->GetReflectionQuality()));
	if (VSyncCheckBox) Settings->SetVSyncEnabled((Values.VSyncState == ECheckBoxState::Checked));
	if (bMonitorChanged)
	{
		const FPlatformRect& Rect = Monitors[Values.MonitorIndex].DisplayRect;
		const int32 Inset = Settings->GetFullscreenMode() == EWindowMode::Windowed ? WindowedMonitorInset : 0;
		Settings->SetWindowPosition(Rect.Left + Inset, Rect.Top + Inset);
	}
	Settings->ApplySettings(false);
	if (bMonitorChanged || PreviousResolution != Settings->GetScreenResolution() || PreviousMode != Settings->GetFullscreenMode())
	{
		ULocalPlayer* Local = GetOwningLocalPlayer();
		UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
		VideoConfirmation = UI ? CreateWidget<UASVideoModeConfirmationWidget>(GetOwningPlayer()) : nullptr;
		if (VideoConfirmation)
		{
			VideoConfirmation->SetSettingsOwner(this);
			VideoConfirmation->OnClosed.BindUObject(this, &ThisClass::RefreshSettings);
			UI->ShowScreen(TEXT("VideoModeConfirmation"), VideoConfirmation, 300);
		}
		else
		{
			Settings->RevertVideoMode();
			Settings->ApplyResolutionSettings(false);
		}
	}
	Settings->SaveSettings();
	if (UASSkillSettingsSubsystem* Skills = UASSkillSettingsSubsystem::Get(GetOwningPlayer()))
	{
		if (SmartCastComboBox && Values.SmartCastIndex >= 0) Skills->SetCastMode(static_cast<EASSkillCastMode>(Values.SmartCastIndex));
		if (WalkToCastCheckBox) Skills->SetWalkToCastWhenOutOfRange(Values.WalkToCastState == ECheckBoxState::Checked);
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* Local = Player->GetSubsystem<UASLocalSettingsSubsystem>())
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
	SetStatusText(FText::FromString(TEXT("설정을 적용하고 저장했습니다.")));
}

void UASSettingsWidget::OpenKeyBindings()
{
	if (!KeyMappingContext)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Settings] Set KeyMappingContext on the settings widget."));
		SetStatusText(FText::FromString(TEXT("키 바인딩에 사용할 입력 매핑을 지정해 주세요.")));
		return;
	}
	if (KeyBindingsPanel)
	{
		KeyBindingsPanel->SetMappingContext(KeyMappingContext);
		ShowTab(3);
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
			SetStatusText(FText::FromString(TEXT("키 바인딩 화면이 지정되지 않았습니다.")));
			return;
		}
		KeyBindingsWidget = CreateWidget<UASKeyBindingsWidget>(GetOwningPlayer(), Class);
	}
	if (!KeyBindingsWidget) return;
	KeyBindingsWidget->SetMappingContext(KeyMappingContext);
	UI->ShowScreen(TEXT("KeyBindings"), KeyBindingsWidget, 100);
}
