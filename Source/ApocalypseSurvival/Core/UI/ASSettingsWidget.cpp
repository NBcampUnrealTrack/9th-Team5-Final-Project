#include "Core/UI/ASSettingsWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASKeyBindingsWidget.h"
#include "Core/UI/ASVideoModeConfirmationWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/GameUserSettings.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"

namespace
{
	void FillQualityOptions(UComboBoxString* Combo, const bool bAllowCustom)
	{
		if (!Combo) return;
		Combo->ClearOptions();
		for (const TCHAR* Label : { TEXT("낮음"), TEXT("중간"), TEXT("높음"), TEXT("매우 높음"), TEXT("시네마틱") }) Combo->AddOption(Label);
		if (bAllowCustom) Combo->AddOption(TEXT("사용자 지정"));
	}

	int32 ReadQuality(const int32 Index, const int32 Current)
	{
		return Index >= 0 && Index <= 4 ? Index : Current;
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
	for (UComboBoxString* Combo : { ShadowQualityComboBox.Get(), TextureQualityComboBox.Get(), EffectsQualityComboBox.Get(), AntiAliasingQualityComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleIndividualQualityChanged);
	}
	if (MasterVolumeSlider) MasterVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleVolumeChanged);
	if (BGMVolumeSlider) BGMVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleBGMVolumeChanged);
	if (SFXVolumeSlider) SFXVolumeSlider->OnValueChanged.AddUniqueDynamic(this, &ThisClass::HandleSFXVolumeChanged);
	for (UComboBoxString* Combo : { WindowModeComboBox.Get(), ResolutionComboBox.Get(), MaxFPSComboBox.Get(), SmartCastComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::HandleSettingsSelectionChanged);
	}
	if (VSyncCheckBox) VSyncCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->OnCheckStateChanged.AddUniqueDynamic(this, &ThisClass::HandleCheckStateChanged);
	RefreshSettings();
}

void UASSettingsWidget::NativeDestruct()
{
	if (VideoConfirmation) VideoConfirmation->RemoveFromParent();
	if (ApplyButton) ApplyButton->OnClicked.RemoveDynamic(this, &ThisClass::ApplyGameSettings);
	if (KeyBindingsButton) KeyBindingsButton->OnClicked.RemoveDynamic(this, &ThisClass::OpenKeyBindings);
	if (BackButton) BackButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleBackRequested);
	if (QualityComboBox) QualityComboBox->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleOverallQualityChanged);
	for (UComboBoxString* Combo : { ShadowQualityComboBox.Get(), TextureQualityComboBox.Get(), EffectsQualityComboBox.Get(), AntiAliasingQualityComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleIndividualQualityChanged);
	}
	if (MasterVolumeSlider) MasterVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleVolumeChanged);
	if (BGMVolumeSlider) BGMVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleBGMVolumeChanged);
	if (SFXVolumeSlider) SFXVolumeSlider->OnValueChanged.RemoveDynamic(this, &ThisClass::HandleSFXVolumeChanged);
	for (UComboBoxString* Combo : { WindowModeComboBox.Get(), ResolutionComboBox.Get(), MaxFPSComboBox.Get(), SmartCastComboBox.Get() })
	{
		if (Combo) Combo->OnSelectionChanged.RemoveDynamic(this, &ThisClass::HandleSettingsSelectionChanged);
	}
	if (VSyncCheckBox) VSyncCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->OnCheckStateChanged.RemoveDynamic(this, &ThisClass::HandleCheckStateChanged);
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

void UASSettingsWidget::PopulateOptions()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings) return;
	if (WindowModeComboBox)
	{
		WindowModeComboBox->ClearOptions();
		for (const TCHAR* Label : { TEXT("전체 화면"), TEXT("테두리 없는 창"), TEXT("창 모드") }) WindowModeComboBox->AddOption(Label);
	}
	Resolutions = { FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080), FIntPoint(2560, 1440) };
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
	FillQualityOptions(QualityComboBox, true);
	for (UComboBoxString* Combo : { ShadowQualityComboBox.Get(), TextureQualityComboBox.Get(), EffectsQualityComboBox.Get(), AntiAliasingQualityComboBox.Get() }) FillQualityOptions(Combo, false);
	if (SmartCastComboBox)
	{
		SmartCastComboBox->ClearOptions();
		for (const TCHAR* Label : { TEXT("즉시 시전"), TEXT("범위 표시 후 키를 놓으면 시전"), TEXT("일반 시전") }) SmartCastComboBox->AddOption(Label);
	}
}

void UASSettingsWidget::RefreshSettings()
{
	UGameUserSettings* Settings = UGameUserSettings::GetGameUserSettings();
	if (!Settings || !SettingsViewModel) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	PopulateOptions();
	PendingOverallQuality = INDEX_NONE;
	FASSettingsValues Values;
	Values.WindowModeIndex = static_cast<int32>(Settings->GetFullscreenMode());
	Values.ResolutionIndex = Resolutions.IndexOfByKey(Settings->GetScreenResolution());
	Values.MaxFPSIndex = FrameRates.IndexOfByKey(Settings->GetFrameRateLimit());
	const int32 Overall = Settings->GetOverallScalabilityLevel();
	Values.OverallQualityIndex = Overall >= 0 && Overall <= 4 ? Overall : 5;
	Values.ShadowQualityIndex = Settings->GetShadowQuality();
	Values.TextureQualityIndex = Settings->GetTextureQuality();
	Values.EffectsQualityIndex = Settings->GetVisualEffectQuality();
	Values.AntiAliasingQualityIndex = Settings->GetAntiAliasingQuality();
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
			Values.RightClickAttackState = Local->IsRightClickAttackEnabled() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		}
	}
	for (USlider* Slider : { MasterVolumeSlider.Get(), BGMVolumeSlider.Get(), SFXVolumeSlider.Get() })
	{
		if (Slider) { Slider->SetMinValue(0.0f); Slider->SetMaxValue(1.0f); }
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
	if (SmartCastComboBox) Values.SmartCastIndex = SmartCastComboBox->GetSelectedIndex();
	if (VSyncCheckBox) Values.VSyncState = VSyncCheckBox->GetCheckedState();
	if (RightClickAttackCheckBox) Values.RightClickAttackState = RightClickAttackCheckBox->GetCheckedState();
	if (MasterVolumeSlider) Values.MasterVolume = MasterVolumeSlider->GetValue();
	if (BGMVolumeSlider) Values.BGMVolume = BGMVolumeSlider->GetValue();
	if (SFXVolumeSlider) Values.SFXVolume = SFXVolumeSlider->GetValue();
	TGuardValue<bool> Updating(bUpdatingUI, true);
	SettingsViewModel->RefreshValues(Values);
	RefreshLegacyDisplay();
}

void UASSettingsWidget::RefreshLegacyDisplay()
{
	if (bUseViewModelBindings || !SettingsViewModel) return;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	const FASSettingsValues& Values = SettingsViewModel->GetSettingsValues();
	if (WindowModeComboBox) WindowModeComboBox->SetSelectedIndex(Values.WindowModeIndex);
	if (ResolutionComboBox) ResolutionComboBox->SetSelectedIndex(Values.ResolutionIndex);
	if (MaxFPSComboBox) MaxFPSComboBox->SetSelectedIndex(Values.MaxFPSIndex);
	if (QualityComboBox) QualityComboBox->SetSelectedIndex(Values.OverallQualityIndex);
	if (ShadowQualityComboBox) ShadowQualityComboBox->SetSelectedIndex(Values.ShadowQualityIndex);
	if (TextureQualityComboBox) TextureQualityComboBox->SetSelectedIndex(Values.TextureQualityIndex);
	if (EffectsQualityComboBox) EffectsQualityComboBox->SetSelectedIndex(Values.EffectsQualityIndex);
	if (AntiAliasingQualityComboBox) AntiAliasingQualityComboBox->SetSelectedIndex(Values.AntiAliasingQualityIndex);
	if (SmartCastComboBox) SmartCastComboBox->SetSelectedIndex(Values.SmartCastIndex);
	if (VSyncCheckBox) VSyncCheckBox->SetCheckedState(Values.VSyncState);
	if (RightClickAttackCheckBox) RightClickAttackCheckBox->SetCheckedState(Values.RightClickAttackState);
	if (MasterVolumeSlider) MasterVolumeSlider->SetValue(Values.MasterVolume);
	if (MasterVolumePercentage) MasterVolumePercentage->SetText(SettingsViewModel->GetMasterVolumeText());
	if (BGMVolumeSlider) BGMVolumeSlider->SetValue(Values.BGMVolume);
	if (BGMPercentage) BGMPercentage->SetText(SettingsViewModel->GetBGMVolumeText());
	if (SFXVolumeSlider) SFXVolumeSlider->SetValue(Values.SFXVolume);
	if (SFXVolumePercentage) SFXVolumePercentage->SetText(SettingsViewModel->GetSFXVolumeText());
	if (SettingsStatusText) SettingsStatusText->SetText(SettingsViewModel->GetStatusText());
}

void UASSettingsWidget::HandleSettingsSelectionChanged(FString Item, ESelectInfo::Type SelectionType)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleCheckStateChanged(bool bChecked)
{
	CaptureSettingsValues();
}

void UASSettingsWidget::HandleOverallQualityChanged(FString Item, ESelectInfo::Type SelectionType)
{
	if (bUpdatingUI || !QualityComboBox || !SettingsViewModel) return;
	const int32 Quality = QualityComboBox->GetSelectedIndex();
	if (Quality < 0 || Quality > 4) return;
	CaptureSettingsValues();
	PendingOverallQuality = Quality;
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	Values.ShadowQualityIndex = Quality;
	Values.TextureQualityIndex = Quality;
	Values.EffectsQualityIndex = Quality;
	Values.AntiAliasingQualityIndex = Quality;
	TGuardValue<bool> Updating(bUpdatingUI, true);
	SettingsViewModel->RefreshValues(Values);
	RefreshLegacyDisplay();
}

void UASSettingsWidget::HandleIndividualQualityChanged(FString Item, ESelectInfo::Type SelectionType)
{
	if (bUpdatingUI || !SettingsViewModel) return;
	CaptureSettingsValues();
	FASSettingsValues Values = SettingsViewModel->GetSettingsValues();
	Values.OverallQualityIndex = 5;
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
	Settings->ConfirmVideoMode();
	if (WindowModeComboBox && Values.WindowModeIndex >= 0)
	{
		Settings->SetFullscreenMode(static_cast<EWindowMode::Type>(Values.WindowModeIndex));
	}
	if (ResolutionComboBox && Resolutions.IsValidIndex(Values.ResolutionIndex)) Settings->SetScreenResolution(Resolutions[Values.ResolutionIndex]);
	if (MaxFPSComboBox && FrameRates.IsValidIndex(Values.MaxFPSIndex)) Settings->SetFrameRateLimit(FrameRates[Values.MaxFPSIndex]);
	if (PendingOverallQuality >= 0) Settings->SetOverallScalabilityLevel(PendingOverallQuality);
	Settings->SetShadowQuality(ReadQuality(Values.ShadowQualityIndex, Settings->GetShadowQuality()));
	Settings->SetTextureQuality(ReadQuality(Values.TextureQualityIndex, Settings->GetTextureQuality()));
	Settings->SetVisualEffectQuality(ReadQuality(Values.EffectsQualityIndex, Settings->GetVisualEffectQuality()));
	Settings->SetAntiAliasingQuality(ReadQuality(Values.AntiAliasingQualityIndex, Settings->GetAntiAliasingQuality()));
	if (VSyncCheckBox) Settings->SetVSyncEnabled((Values.VSyncState == ECheckBoxState::Checked));
	Settings->ApplySettings(false);
	if (PreviousResolution != Settings->GetScreenResolution() || PreviousMode != Settings->GetFullscreenMode())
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
	}
	if (ULocalPlayer* Player = GetOwningLocalPlayer())
	{
		if (UASLocalSettingsSubsystem* Local = Player->GetSubsystem<UASLocalSettingsSubsystem>())
		{
			if (MasterVolumeSlider) Local->SetMasterVolume(Values.MasterVolume);
			if (BGMVolumeSlider) Local->SetBGMVolume(Values.BGMVolume);
			if (SFXVolumeSlider) Local->SetSFXVolume(Values.SFXVolume);
			if (RightClickAttackCheckBox) Local->SetRightClickAttackEnabled((Values.RightClickAttackState == ECheckBoxState::Checked));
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
	ULocalPlayer* Local = GetOwningLocalPlayer();
	UASUIManagerSubsystem* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	if (!KeyBindingsWidget) KeyBindingsWidget = CreateWidget<UASKeyBindingsWidget>(GetOwningPlayer());
	if (!KeyBindingsWidget) return;
	KeyBindingsWidget->SetMappingContext(KeyMappingContext);
	UI->ShowScreen(TEXT("KeyBindings"), KeyBindingsWidget, 100);
}
