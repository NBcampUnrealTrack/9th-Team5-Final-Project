#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"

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
	TestEqual(TEXT("Tab starts at display"), Model->GetActiveTab(), 0);
	Model->SetActiveTab(3);
	TestEqual(TEXT("Tab changes"), Model->GetActiveTab(), 3);
	Model->SetActiveTab(9);
	TestEqual(TEXT("Out of range tab is ignored"), Model->GetActiveTab(), 3);
	Model->SetStatusText(FText::FromString(TEXT("Saved")));
	TestEqual(TEXT("Status text"), Model->GetStatusText().ToString(), FString(TEXT("Saved")));
	Model->RemoveFieldValueChangedDelegate(UASSettingsViewModel::FFieldNotificationClassDescriptor::SettingsValues, Handle);
	return true;
}

#endif
