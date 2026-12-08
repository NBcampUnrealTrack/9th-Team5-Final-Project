#include "Core/UI/ViewModels/ASSettingsViewModel.h"

#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"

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
		return FText::Format(NSLOCTEXT("ASSettings", "PercentageFormat", "{0}%"),
			FText::AsNumber(FMath::RoundToInt(Value * 100.0f)));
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
	const bool bValuesChanged = !FASSettingsValues::StaticStruct()->CompareScriptStruct(&SettingsValues, &NewValues, 0);
	SettingsValues = NewValues;
	UE_MVVM_SET_PROPERTY_VALUE(bHasPendingChanges, HasDeferredDifference(SettingsValues, AppliedValues));
	if (bForceNotify || bValuesChanged)
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SettingsValues);
	}
}

void UASSettingsViewModel::SetAppliedValues(const FASSettingsValues& Values, const bool bResetDraft)
{
	AppliedValues = Values;
	if (bResetDraft)
	{
		RefreshValues(AppliedValues, true);
	}
	else
	{
		UE_MVVM_SET_PROPERTY_VALUE(bHasPendingChanges, HasDeferredDifference(SettingsValues, AppliedValues));
	}
}

bool UASSettingsViewModel::HasDeferredDifference(const FASSettingsValues& A, const FASSettingsValues& B)
{
	return A.WindowModeIndex != B.WindowModeIndex
		|| A.ResolutionIndex != B.ResolutionIndex
		|| A.MaxFPSIndex != B.MaxFPSIndex
		|| A.MonitorIndex != B.MonitorIndex
		|| A.VSyncState != B.VSyncState
		|| A.OverallQualityIndex != B.OverallQualityIndex
		|| A.TextureQualityIndex != B.TextureQualityIndex
		|| A.EffectsQualityIndex != B.EffectsQualityIndex
		|| A.ShadowQualityIndex != B.ShadowQualityIndex
		|| A.AntiAliasingQualityIndex != B.AntiAliasingQualityIndex
		|| A.GlobalIlluminationQualityIndex != B.GlobalIlluminationQualityIndex
		|| A.ReflectionQualityIndex != B.ReflectionQualityIndex;
}

const TArray<FText>& UASSettingsViewModel::GetQualityLevelOptions(const bool bLowestIsOff)
{
	static const TArray<FText> StandardOptions =
	{
		NSLOCTEXT("ASSettings", "QualityLow", "낮음"),
		NSLOCTEXT("ASSettings", "QualityMedium", "중간"),
		NSLOCTEXT("ASSettings", "QualityHigh", "높음"),
		NSLOCTEXT("ASSettings", "QualityVeryHigh", "매우 높음"),
	};
	static const TArray<FText> OptionsWithOff =
	{
		NSLOCTEXT("ASSettings", "QualityOff", "끄기"),
		StandardOptions[1],
		StandardOptions[2],
		StandardOptions[3],
	};
	return bLowestIsOff ? OptionsWithOff : StandardOptions;
}

bool UASSettingsViewModel::IsLowestQualityOff(const EASQualityGroup Group)
{
	return Group == EASQualityGroup::Shadow
		|| Group == EASQualityGroup::AntiAliasing
		|| Group == EASQualityGroup::GlobalIllumination
		|| Group == EASQualityGroup::Reflection;
}

const TArray<FText>& UASSettingsViewModel::GetWindowModeOptions()
{
	static const TArray<FText> Options =
	{
		NSLOCTEXT("ASSettings", "WindowModeFullscreen", "전체 화면"),
		NSLOCTEXT("ASSettings", "WindowModeBorderless", "테두리 없는 창"),
		NSLOCTEXT("ASSettings", "WindowModeWindowed", "창 모드"),
	};
	return Options;
}

const TArray<FText>& UASSettingsViewModel::GetSmartCastOptions()
{
	static const TArray<FText> Options =
	{
		NSLOCTEXT("ASSettings", "QuickCast", "즉시 시전"),
		NSLOCTEXT("ASSettings", "QuickCastWithIndicator", "범위 표시 후 키를 놓으면 시전"),
		NSLOCTEXT("ASSettings", "NormalCast", "일반 시전"),
	};
	return Options;
}

FText UASSettingsViewModel::GetSmartCastDescription(const int32 Index)
{
	if (!GetSmartCastOptions().IsValidIndex(Index)) return FText::GetEmpty();

	switch (static_cast<EASSkillCastMode>(Index))
	{
	case EASSkillCastMode::QuickCast:
		return NSLOCTEXT("ASSettings", "QuickCastDescription", "키를 누르면 바로 시전합니다.");
	case EASSkillCastMode::QuickCastWithIndicator:
		return NSLOCTEXT("ASSettings", "QuickCastWithIndicatorDescription", "키를 누르고 있으면 범위가 보이고, 떼면 시전합니다.");
	case EASSkillCastMode::NormalCast:
		return NSLOCTEXT("ASSettings", "NormalCastDescription", "키를 누르면 범위가 보이고, 왼쪽 클릭으로 시전합니다. 오른쪽 클릭이나 같은 키로 취소합니다.");
	}
	return FText::GetEmpty();
}

FText UASSettingsViewModel::GetFooterHint(const EASSettingsTab Tab)
{
	switch (Tab)
	{
	case EASSettingsTab::Display:
		return NSLOCTEXT("ASSettings", "DisplayFooterHint", "화면 설정은 적용을 눌러야 반영됩니다.");
	case EASSettingsTab::Graphics:
		return NSLOCTEXT("ASSettings", "GraphicsFooterHint", "그래픽 설정은 적용을 눌러야 반영됩니다.");
	case EASSettingsTab::Audio:
		return NSLOCTEXT("ASSettings", "AudioFooterHint", "사운드 설정은 바로 저장됩니다.");
	case EASSettingsTab::Gameplay:
		return NSLOCTEXT("ASSettings", "GameplayFooterHint", "게임플레이 설정은 바로 저장됩니다.");
	case EASSettingsTab::KeyBindings:
		return NSLOCTEXT("ASSettings", "KeyBindingsFooterHint", "키 설정은 바로 저장됩니다.");
	case EASSettingsTab::Developer:
		return FText::GetEmpty();
	}
	return FText::GetEmpty();
}

FText UASSettingsViewModel::GetCustomQualityDescription()
{
	return NSLOCTEXT("ASSettings", "CustomQualityDescription", "사용자 지정: 세부 품질이 프리셋과 다릅니다.");
}

FText UASSettingsViewModel::GetLegacyCustomQualityOption()
{
	return NSLOCTEXT("ASSettings", "CustomQuality", "사용자 지정");
}

FText UASSettingsViewModel::GetUnlimitedFrameRateText()
{
	return NSLOCTEXT("ASSettings", "UnlimitedFrameRate", "제한 없음");
}

FText UASSettingsViewModel::GetResolutionOptionText(const FIntPoint Resolution)
{
	const FNumberFormattingOptions& NumberFormat = FNumberFormattingOptions::DefaultNoGrouping();
	return FText::Format(NSLOCTEXT("ASSettings", "ResolutionFormat", "{0} x {1}"),
		FText::AsNumber(Resolution.X, &NumberFormat), FText::AsNumber(Resolution.Y, &NumberFormat));
}

FText UASSettingsViewModel::GetFrameRateOptionText(const float FrameRate)
{
	if (FrameRate == 0.0f) return GetUnlimitedFrameRateText();

	return FText::Format(NSLOCTEXT("ASSettings", "FrameRateFormat", "{0} FPS"),
		FText::AsNumber(FrameRate, &FNumberFormattingOptions::DefaultNoGrouping()));
}

FText UASSettingsViewModel::GetSettingsAppliedText()
{
	return NSLOCTEXT("ASSettings", "SettingsApplied", "설정을 적용하고 저장했습니다.");
}

FText UASSettingsViewModel::GetMissingKeyMappingText()
{
	return NSLOCTEXT("ASSettings", "MissingKeyMapping", "키 바인딩에 사용할 입력 매핑을 지정해 주세요.");
}

FText UASSettingsViewModel::GetMissingKeyBindingsWidgetText()
{
	return NSLOCTEXT("ASSettings", "MissingKeyBindingsWidget", "키 바인딩 화면이 지정되지 않았습니다.");
}

const FASSettingsConfirmText& UASSettingsViewModel::GetConfirmText(const EASSettingsConfirm Confirm)
{
	static const FASSettingsConfirmText UnsavedClose =
	{
		NSLOCTEXT("ASSettings", "UnsavedCloseTitle", "변경 사항을 적용할까요?"),
		NSLOCTEXT("ASSettings", "UnsavedCloseBody", "화면·그래픽 설정에 적용하지 않은 변경이 있습니다."),
		NSLOCTEXT("ASSettings", "UnsavedCloseApply", "적용"),
		NSLOCTEXT("ASSettings", "UnsavedCloseDiscard", "버리기"),
	};
	static const FASSettingsConfirmText ResetTab =
	{
		NSLOCTEXT("ASSettings", "ResetTabTitle", "기본값으로 되돌릴까요?"),
		NSLOCTEXT("ASSettings", "ResetTabBody", "현재 탭의 설정만 되돌립니다."),
		NSLOCTEXT("ASSettings", "ResetTabConfirm", "되돌리기"),
		FText::GetEmpty(),
	};
	static const FASSettingsConfirmText Empty;

	switch (Confirm)
	{
	case EASSettingsConfirm::UnsavedClose:
		return UnsavedClose;
	case EASSettingsConfirm::ResetTab:
		return ResetTab;
	case EASSettingsConfirm::None:
		return Empty;
	}
	return Empty;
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

void UASSettingsViewModel::SetActiveTab(const EASSettingsTab Tab)
{
	if (Tab > EASSettingsTab::KeyBindings || Tab == ActiveTab) return;

	const FText NewHint = GetFooterHint(Tab);
	const bool bHintChanged = !FooterHintText.EqualTo(NewHint);
	ActiveTab = Tab;
	FooterHintText = NewHint;

	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ActiveTab);
	if (bHintChanged) UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(FooterHintText);
}

void UASSettingsViewModel::SetActiveConfirm(const EASSettingsConfirm Confirm)
{
	UE_MVVM_SET_PROPERTY_VALUE(ActiveConfirm, Confirm);
}
