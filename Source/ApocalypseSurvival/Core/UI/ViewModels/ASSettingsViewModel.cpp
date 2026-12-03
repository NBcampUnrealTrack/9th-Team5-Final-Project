#include "Core/UI/ViewModels/ASSettingsViewModel.h"

#include "Core/Settings/ASLocalSettingsSubsystem.h"

void UASSettingsViewModel::RefreshValues(const FASSettingsValues& Values, const bool bForceNotify)
{
	FASSettingsValues NewValues = Values;
	NewValues.MasterVolume = FMath::Clamp(NewValues.MasterVolume, 0.0f, 1.0f);
	NewValues.BGMVolume = FMath::Clamp(NewValues.BGMVolume, 0.0f, 1.0f);
	NewValues.SFXVolume = FMath::Clamp(NewValues.SFXVolume, 0.0f, 1.0f);
	NewValues.AmbientVolume = FMath::Clamp(NewValues.AmbientVolume, 0.0f, 1.0f);
	NewValues.CameraScrollSpeed = FMath::Clamp(NewValues.CameraScrollSpeed, UASLocalSettingsSubsystem::MinCameraScrollSpeed, UASLocalSettingsSubsystem::MaxCameraScrollSpeed);
	NewValues.Brightness = FMath::Clamp(NewValues.Brightness, UASLocalSettingsSubsystem::MinBrightness, UASLocalSettingsSubsystem::MaxBrightness);
	const auto Percentage = [](float Value)
	{
		return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Value * 100.0f)));
	};
	const FText Master = Percentage(NewValues.MasterVolume);
	const FText BGM = Percentage(NewValues.BGMVolume);
	const FText SFX = Percentage(NewValues.SFXVolume);
	const FText Ambient = Percentage(NewValues.AmbientVolume);
	const FText ScrollSpeed = Percentage(NewValues.CameraScrollSpeed);
	const FText Brightness = Percentage(NewValues.Brightness);
	if (!BrightnessText.EqualTo(Brightness)) UE_MVVM_SET_PROPERTY_VALUE(BrightnessText, Brightness);
	if (!MasterVolumeText.EqualTo(Master)) UE_MVVM_SET_PROPERTY_VALUE(MasterVolumeText, Master);
	if (!BGMVolumeText.EqualTo(BGM)) UE_MVVM_SET_PROPERTY_VALUE(BGMVolumeText, BGM);
	if (!SFXVolumeText.EqualTo(SFX)) UE_MVVM_SET_PROPERTY_VALUE(SFXVolumeText, SFX);
	if (!AmbientVolumeText.EqualTo(Ambient)) UE_MVVM_SET_PROPERTY_VALUE(AmbientVolumeText, Ambient);
	if (!CameraScrollSpeedText.EqualTo(ScrollSpeed)) UE_MVVM_SET_PROPERTY_VALUE(CameraScrollSpeedText, ScrollSpeed);
	if (bForceNotify || !FASSettingsValues::StaticStruct()->CompareScriptStruct(&SettingsValues, &NewValues, 0))
	{
		SettingsValues = NewValues;
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SettingsValues);
	}
}

const TArray<FText>& UASSettingsViewModel::GetDamageNumberModeOptions()
{
	static const TArray<FText> Options =
	{
		NSLOCTEXT("ASSettings", "DamageNumbersOwnOnly", "내 데미지만"),
		NSLOCTEXT("ASSettings", "DamageNumbersAllPlayers", "모든 플레이어"),
		NSLOCTEXT("ASSettings", "DamageNumbersOff", "끄기"),
	};
	return Options;
}

void UASSettingsViewModel::SelectDamageNumberMode(const int32 OptionIndex)
{
	if (!GetDamageNumberModeOptions().IsValidIndex(OptionIndex)) return;
	FASSettingsValues NewValues = SettingsValues;
	NewValues.DamageNumberMode = static_cast<EASDamageNumberMode>(OptionIndex);
	RefreshValues(NewValues);
}

void UASSettingsViewModel::ApplyDamageNumberMode(UASLocalSettingsSubsystem& LocalSettings) const
{
	LocalSettings.SetDamageNumberMode(SettingsValues.DamageNumberMode);
}

void UASSettingsViewModel::SetStatusText(const FText& Text)
{
	if (!StatusText.EqualTo(Text)) UE_MVVM_SET_PROPERTY_VALUE(StatusText, Text);
}

void UASSettingsViewModel::SetActiveTab(const int32 TabIndex)
{
	if (TabIndex < 0 || TabIndex >= TabCount) return;
	UE_MVVM_SET_PROPERTY_VALUE(ActiveTabIndex, TabIndex);
}
