#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Audio/ASAmbientAudioSettings.h"
#include "Core/Settings/ASDisplayDefaultsSettings.h"
#include "Core/Settings/ASGraphicsPresetSettings.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"
#include "Skills/Settings/ASSkillSettingsSaveGame.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsViewModelTest,
	"ApocalypseSurvival.UI.SettingsViewModel.DraftAndNotifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsViewModelTest::RunTest(const FString& Parameters)
{
	UASSettingsViewModel* Model = NewObject<UASSettingsViewModel>();
	int32 Changes = 0;
	const FDelegateHandle Handle = Model->AddFieldValueChangedDelegate(
		UASSettingsViewModel::FFieldNotificationClassDescriptor::SettingsValues,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&Changes](UObject*, UE::FieldNotification::FFieldId) { ++Changes; }));
	FASSettingsValues Values;
	Values.MasterVolume = 0.6f;
	Values.BGMVolume = -0.1f;
	Values.SFXVolume = 1.2f;
	Values.WindowModeIndex = 2;
	Values.ResolutionIndex = 1;
	Values.VSyncState = ECheckBoxState::Checked;
	Values.RightClickAttackState = ECheckBoxState::Unchecked;
	Values.CameraScrollSpeed = 5.0f;
	Model->RefreshValues(Values);
	TestEqual(TEXT("Master percentage"), Model->GetMasterVolumeText().ToString(), FString(TEXT("60%")));
	TestEqual(TEXT("Scroll speed clamps to the maximum"), Model->GetSettingsValues().CameraScrollSpeed, 2.0f);
	TestEqual(TEXT("Scroll speed percentage"), Model->GetCameraScrollSpeedText().ToString(), FString(TEXT("200%")));
	TestEqual(TEXT("BGM clamps to zero"), Model->GetSettingsValues().BGMVolume, 0.0f);
	TestEqual(TEXT("SFX clamps to one"), Model->GetSettingsValues().SFXVolume, 1.0f);
	TestEqual(TEXT("Window mode draft"), Model->GetSettingsValues().WindowModeIndex, 2);
	TestEqual(TEXT("Resolution draft"), Model->GetSettingsValues().ResolutionIndex, 1);
	TestEqual(TEXT("VSync draft"), Model->GetSettingsValues().VSyncState, ECheckBoxState::Checked);
	TestEqual(TEXT("Changed snapshot notifies once"), Changes, 1);
	Model->RefreshValues(Values);
	TestEqual(TEXT("Identical snapshot does not notify"), Changes, 1);
	Model->RefreshValues(Values, true);
	TestEqual(TEXT("Rebuilt combo options can force selection refresh"), Changes, 2);
	FASSettingsValues Applied = Model->GetSettingsValues();
	Applied.MasterVolume = 1.0f;
	Applied.SmartCastIndex = 2;
	Model->RefreshValues(Applied);
	TestEqual(TEXT("Master returns to 100 percent"), Model->GetMasterVolumeText().ToString(), FString(TEXT("100%")));
	TestEqual(TEXT("Cast mode draft"), Model->GetSettingsValues().SmartCastIndex, 2);
	FASSettingsValues Extra = Model->GetSettingsValues();
	Extra.Brightness = 3.0f;
	Model->RefreshValues(Extra);
	TestEqual(TEXT("Brightness clamps to the maximum"), Model->GetSettingsValues().Brightness, 1.5f);
	TestEqual(TEXT("Brightness percentage"), Model->GetBrightnessText().ToString(), FString(TEXT("150%")));
	const int32 ChangesBeforeMonitor = Changes;
	FASSettingsValues Monitor = Model->GetSettingsValues();
	Monitor.MonitorIndex = 1;
	Model->RefreshValues(Monitor);
	TestEqual(TEXT("Monitor index is stored"), Model->GetSettingsValues().MonitorIndex, 1);
	TestEqual(TEXT("Monitor change notifies"), Changes, ChangesBeforeMonitor + 1);
	Model->RefreshValues(Monitor);
	TestEqual(TEXT("Same monitor does not notify"), Changes, ChangesBeforeMonitor + 1);
	TestEqual(TEXT("Tab starts at display"), Model->GetActiveTab(), EASSettingsTab::Display);
	Model->SetActiveTab(EASSettingsTab::KeyBindings);
	TestEqual(TEXT("Tab changes"), Model->GetActiveTab(), EASSettingsTab::KeyBindings);
	Model->SetActiveTab(static_cast<EASSettingsTab>(MAX_uint8));
	TestEqual(TEXT("Out of range tab is ignored"), Model->GetActiveTab(), EASSettingsTab::KeyBindings);
	Model->SetStatusText(FText::FromString(TEXT("Saved")));
	TestEqual(TEXT("Status text"), Model->GetStatusText().ToString(), FString(TEXT("Saved")));
	Model->RemoveFieldValueChangedDelegate(UASSettingsViewModel::FFieldNotificationClassDescriptor::SettingsValues, Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsViewModelTabsTest,
	"ApocalypseSurvival.UI.SettingsViewModel.Tabs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsViewModelTabsTest::RunTest(const FString& Parameters)
{
	UASSettingsViewModel* Model = NewObject<UASSettingsViewModel>();
	TestEqual(TEXT("Starts on Display"), Model->GetActiveTab(), EASSettingsTab::Display);
	TestFalse(TEXT("Developer tab starts hidden"), Model->IsDeveloperTabVisible());
	Model->SetActiveTab(EASSettingsTab::Developer);
	TestEqual(TEXT("Hidden Developer tab is ignored"), Model->GetActiveTab(), EASSettingsTab::Display);

	int32 FooterChanges = 0;
	const FDelegateHandle FooterHandle = Model->AddFieldValueChangedDelegate(
		UASSettingsViewModel::FFieldNotificationClassDescriptor::FooterHintText,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&FooterChanges](UObject*, UE::FieldNotification::FFieldId) { ++FooterChanges; }));

	const TPair<EASSettingsTab, const TCHAR*> Tabs[] =
	{
		{ EASSettingsTab::Display, TEXT("화면 설정은 적용을 눌러야 반영됩니다.") },
		{ EASSettingsTab::Graphics, TEXT("그래픽 설정은 적용을 눌러야 반영됩니다.") },
		{ EASSettingsTab::Audio, TEXT("사운드 설정은 바로 저장됩니다.") },
		{ EASSettingsTab::Gameplay, TEXT("게임플레이 설정은 바로 저장됩니다.") },
		{ EASSettingsTab::KeyBindings, TEXT("키 설정은 바로 저장됩니다.") },
	};
	for (const auto& [Tab, Hint] : Tabs)
	{
		Model->SetActiveTab(Tab);
		TestEqual(TEXT("Requested tab is active"), Model->GetActiveTab(), Tab);
		TestEqual(TEXT("Active tab footer hint"), Model->GetFooterHintText().ToString(), FString(Hint));
		TestTrue(TEXT("Reset is available on every active tab"), Model->CanResetActiveTab());
	}
	Model->SetActiveTab(EASSettingsTab::Developer);
	TestEqual(TEXT("Footer notifies on each actual tab change"), FooterChanges, static_cast<int32>(UE_ARRAY_COUNT(Tabs)) - 1);
	TestEqual(TEXT("Developer tab cannot be selected"), Model->GetActiveTab(), EASSettingsTab::KeyBindings);
	TestFalse(TEXT("Developer tab remains hidden"), Model->IsDeveloperTabVisible());
	Model->RemoveFieldValueChangedDelegate(UASSettingsViewModel::FFieldNotificationClassDescriptor::FooterHintText, FooterHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsViewModelPendingChangesTest,
	"ApocalypseSurvival.UI.SettingsViewModel.PendingChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsViewModelPendingChangesTest::RunTest(const FString& Parameters)
{
	UASSettingsViewModel* Model = NewObject<UASSettingsViewModel>();
	const FASSettingsValues Applied;
	Model->SetAppliedValues(Applied);
	Model->RefreshValues(Applied);
	TestFalse(TEXT("Identical settings have no pending changes"), Model->HasPendingChanges());
	int32 Changes = 0;
	const FDelegateHandle Handle = Model->AddFieldValueChangedDelegate(
		UASSettingsViewModel::FFieldNotificationClassDescriptor::bHasPendingChanges,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&Changes](UObject*, UE::FieldNotification::FFieldId) { ++Changes; }));

	FASSettingsValues Immediate = Applied;
	Immediate.MasterVolume *= 0.5f;
	Immediate.Brightness *= 1.2f;
	Immediate.SmartCastIndex = 1;
	Model->RefreshValues(Immediate);
	TestFalse(TEXT("Immediate settings do not create pending changes"), Model->HasPendingChanges());
	TestEqual(TEXT("Immediate settings do not notify pending changes"), Changes, 0);

	FASSettingsValues Resolution = Immediate;
	Resolution.ResolutionIndex = 0;
	Model->RefreshValues(Resolution);
	TestTrue(TEXT("Resolution creates pending changes"), Model->HasPendingChanges());
	TestEqual(TEXT("First deferred change notifies"), Changes, 1);

	FASSettingsValues VSync = Immediate;
	VSync.VSyncState = ECheckBoxState::Checked;
	Model->RefreshValues(VSync);
	TestTrue(TEXT("VSync alone creates pending changes"), Model->HasPendingChanges());
	TestTrue(TEXT("Deferred comparison includes VSync"), UASSettingsViewModel::HasDeferredDifference(Applied, VSync));

	FASSettingsValues Shadow = Immediate;
	Shadow.ShadowQualityIndex = 1;
	Model->RefreshValues(Shadow);
	TestTrue(TEXT("Shadow quality alone creates pending changes"), Model->HasPendingChanges());
	TestTrue(TEXT("Deferred comparison includes shadow quality"), UASSettingsViewModel::HasDeferredDifference(Applied, Shadow));
	TestEqual(TEXT("Different deferred settings keep pending state without renotifying"), Changes, 1);

	Model->SetAppliedValues(Shadow);
	TestFalse(TEXT("Updating the baseline to the draft clears pending state"), Model->HasPendingChanges());
	TestEqual(TEXT("Clearing pending state notifies once"), Changes, 2);
	Model->SetAppliedValues(Resolution, true);
	TestFalse(TEXT("Reloading the applied snapshot replaces the draft and baseline together"), Model->HasPendingChanges());
	TestEqual(TEXT("Reloading the snapshot does not temporarily mark it pending"), Changes, 2);
	TestEqual(TEXT("Reloading replaces the draft's selection"), Model->GetSettingsValues().ResolutionIndex, Resolution.ResolutionIndex);
	Model->RemoveFieldValueChangedDelegate(UASSettingsViewModel::FFieldNotificationClassDescriptor::bHasPendingChanges, Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsViewModelOptionsTest,
	"ApocalypseSurvival.UI.SettingsViewModel.Options",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsViewModelOptionsTest::RunTest(const FString& Parameters)
{
	const TArray<FText>& Standard = UASSettingsViewModel::GetQualityLevelOptions(false);
	const TArray<FText>& WithOff = UASSettingsViewModel::GetQualityLevelOptions(true);
	if (!TestEqual(TEXT("Four standard quality options"), Standard.Num(), 4)
		|| !TestEqual(TEXT("Four quality options with Off"), WithOff.Num(), 4))
	{
		return false;
	}
	TestEqual(TEXT("Standard quality starts at Low"), Standard[0].ToString(), FString(TEXT("낮음")));
	TestEqual(TEXT("Quality with Off starts at Off"), WithOff[0].ToString(), FString(TEXT("끄기")));
	TestTrue(TEXT("Shadow can be turned off"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::Shadow));
	TestTrue(TEXT("Anti-aliasing can be turned off"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::AntiAliasing));
	TestTrue(TEXT("Global illumination can be turned off"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::GlobalIllumination));
	TestTrue(TEXT("Reflection can be turned off"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::Reflection));
	TestFalse(TEXT("Texture starts at Low"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::Texture));
	TestFalse(TEXT("Effects start at Low"), UASSettingsViewModel::IsLowestQualityOff(EASQualityGroup::Effects));

	const TArray<FText>& SmartCastOptions = UASSettingsViewModel::GetSmartCastOptions();
	TestEqual(TEXT("Three smart cast options"), SmartCastOptions.Num(), 3);
	TSet<FString> Descriptions;
	for (int32 Index = 0; Index < SmartCastOptions.Num(); ++Index)
	{
		const FText Description = UASSettingsViewModel::GetSmartCastDescription(Index);
		TestFalse(TEXT("Smart cast option has a description"), Description.IsEmpty());
		Descriptions.Add(Description.ToString());
	}
	TestEqual(TEXT("Smart cast descriptions are distinct"), Descriptions.Num(), SmartCastOptions.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsReworkDefaultsTest,
	"ApocalypseSurvival.UI.SettingsRework.Defaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsReworkDefaultsTest::RunTest(const FString& Parameters)
{
	const FASSettingsValues Values = UASSettingsWidget::GetDefaultValues(2, 4, 7);
	const UASLocalSettingsSaveGame* Local = GetDefault<UASLocalSettingsSaveGame>();
	const UASSkillSettingsSaveGame* Skills = GetDefault<UASSkillSettingsSaveGame>();
	const UASGraphicsPresetSettings* Graphics = GetDefault<UASGraphicsPresetSettings>();
	TestEqual(TEXT("Primary monitor index"), Values.MonitorIndex, 2);
	TestEqual(TEXT("Default resolution index"), Values.ResolutionIndex, 4);
	TestEqual(TEXT("Unlimited FPS index"), Values.MaxFPSIndex, 7);
	TestEqual(TEXT("First run window mode"), Values.WindowModeIndex,
		static_cast<int32>(GetDefault<UASDisplayDefaultsSettings>()->FirstRunWindowMode.GetValue()));
	TestEqual(TEXT("VSync off"), Values.VSyncState, ECheckBoxState::Unchecked);
	TestEqual(TEXT("Brightness from local settings"), Values.Brightness, Local->Brightness);
	if (TestTrue(TEXT("At least one preset is configured"), !Graphics->Presets.IsEmpty()))
	{
		const int32 Index = FMath::Clamp(Graphics->DefaultPresetIndex, 0, Graphics->Presets.Num() - 1);
		const FASGraphicsPreset Preset = UASGraphicsPresetSettings::ClampPreset(Graphics->Presets[Index]);
		TestEqual(TEXT("Configured preset index"), Values.OverallQualityIndex, Index);
		TestEqual(TEXT("Texture default"), Values.TextureQualityIndex, Preset.Texture);
		TestEqual(TEXT("Effects default"), Values.EffectsQualityIndex, Preset.Effects);
		TestEqual(TEXT("Shadow default"), Values.ShadowQualityIndex, Preset.Shadow);
		TestEqual(TEXT("AA default"), Values.AntiAliasingQualityIndex, Preset.AntiAliasing);
		TestEqual(TEXT("GI default"), Values.GlobalIlluminationQualityIndex, Preset.GlobalIllumination);
		TestEqual(TEXT("Reflection default"), Values.ReflectionQualityIndex, Preset.Reflection);
	}
	TestEqual(TEXT("Master default"), Values.MasterVolume, Local->MasterVolume);
	TestEqual(TEXT("BGM default"), Values.BGMVolume, Local->BGMVolume);
	TestEqual(TEXT("SFX default"), Values.SFXVolume, Local->SFXVolume);
	TestEqual(TEXT("Ambient default"), Values.AmbientVolume, GetDefault<UASAmbientAudioSettings>()->DefaultAmbientVolume);
	TestEqual(TEXT("Mute while unfocused"), Values.MuteWhenUnfocusedState == ECheckBoxState::Checked, Local->bMuteWhenUnfocused);
	TestEqual(TEXT("Smart cast default"), Values.SmartCastIndex, static_cast<int32>(Skills->CastMode));
	TestEqual(TEXT("Walk to cast"), Values.WalkToCastState == ECheckBoxState::Checked, Skills->bWalkToCastWhenOutOfRange);
	TestEqual(TEXT("Right-click attack"), Values.RightClickAttackState == ECheckBoxState::Checked, Local->bRightClickAttackEnabled);
	TestEqual(TEXT("Camera scroll speed"), Values.CameraScrollSpeed, Local->CameraScrollSpeed);
	TestEqual(TEXT("Damage number mode"), Values.DamageNumberMode, Local->DamageNumberMode);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsReworkNavigationTest,
	"ApocalypseSurvival.UI.SettingsRework.Navigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASSettingsReworkNavigationTest::RunTest(const FString& Parameters)
{
	using ETab = EASSettingsTab;
	const ETab Tabs[] = { ETab::Display, ETab::Graphics, ETab::Audio, ETab::Gameplay, ETab::KeyBindings };
	TestEqual(TEXT("First tab stops"), UASSettingsWidget::GetAdjacentTab(Tabs[0], -1), Tabs[0]);
	for (int32 Index = 1; Index < UE_ARRAY_COUNT(Tabs); ++Index)
	{
		TestEqual(TEXT("Next visible tab"), UASSettingsWidget::GetAdjacentTab(Tabs[Index - 1], 1), Tabs[Index]);
		TestEqual(TEXT("Previous visible tab"), UASSettingsWidget::GetAdjacentTab(Tabs[Index], -1), Tabs[Index - 1]);
	}
	TestEqual(TEXT("Last tab stops before Developer"), UASSettingsWidget::GetAdjacentTab(ETab::KeyBindings, 1), ETab::KeyBindings);
	TestEqual(TEXT("Legacy Developer index maps to a visible tab"), UASSettingsWidget::GetAdjacentTab(ETab::Developer, 1), ETab::KeyBindings);
	FASSettingsValues Values;
	Values.TextureQualityIndex = Values.EffectsQualityIndex = 1;
	Values.ShadowQualityIndex = Values.AntiAliasingQualityIndex = Values.GlobalIlluminationQualityIndex = Values.ReflectionQualityIndex = 0;
	TestEqual(TEXT("Average below rounding threshold steps up from zero"), UASSettingsWidget::GetSteppedPresetIndex(Values, 1, 4), 1);
	TestEqual(TEXT("Average below rounding threshold steps down to zero"), UASSettingsWidget::GetSteppedPresetIndex(Values, -1, 4), 0);
	Values.ShadowQualityIndex = 1;
	TestEqual(TEXT("Exact half rounds up"), UASSettingsWidget::GetSteppedPresetIndex(Values, 1, 4), 2);
	Values.TextureQualityIndex = Values.EffectsQualityIndex = Values.ShadowQualityIndex = 3;
	Values.AntiAliasingQualityIndex = Values.GlobalIlluminationQualityIndex = Values.ReflectionQualityIndex = 3;
	TestEqual(TEXT("Upper preset stops"), UASSettingsWidget::GetSteppedPresetIndex(Values, 1, 4), 3);
	TestEqual(TEXT("Upper preset steps down"), UASSettingsWidget::GetSteppedPresetIndex(Values, -1, 4), 2);
	TestEqual(TEXT("No configured presets"), UASSettingsWidget::GetSteppedPresetIndex(Values, 1, 0), INDEX_NONE);
	return true;
}

#endif
