#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ViewModels/ASSettingsViewModel.h"
#include "Kismet/GameplayStatics.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmbientVolumePersistenceTest,
	"ApocalypseSurvival.Audio.AmbientVolumePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmbientVolumePersistenceTest::RunTest(const FString& Parameters)
{
	UASLocalSettingsSaveGame* Settings = NewObject<UASLocalSettingsSaveGame>();
	TestEqual(TEXT("New saves default ambient volume to full"), Settings->AmbientVolume, 1.0f);
	Settings->AmbientVolume = 0.35f;
	Settings->bAmbientVolumeInitialized = true;
	TArray<uint8> Data;
	if (!TestTrue(TEXT("Serialize ambient settings"), UGameplayStatics::SaveGameToMemory(Settings, Data))) return false;
	const UASLocalSettingsSaveGame* Loaded = Cast<UASLocalSettingsSaveGame>(UGameplayStatics::LoadGameFromMemory(Data));
	if (!TestNotNull(TEXT("Restore saved settings"), Loaded)) return false;
	TestEqual(TEXT("Ambient volume is restored"), Loaded->AmbientVolume, 0.35f);
	TestTrue(TEXT("Initialized flag is restored"), Loaded->bAmbientVolumeInitialized);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmbientVolumeInitializationTest,
	"ApocalypseSurvival.Audio.AmbientVolumeInitialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmbientVolumeInitializationTest::RunTest(const FString& Parameters)
{
	float Ambient = 1.0f;
	bool bInitialized = false;
	UASLocalSettingsSubsystem::InitializeAmbientVolume(Ambient, bInitialized, 0.4f);
	TestEqual(TEXT("Legacy saves receive the configured default"), Ambient, 0.4f);
	TestTrue(TEXT("Legacy saves are marked initialized"), bInitialized);
	UASLocalSettingsSubsystem::InitializeAmbientVolume(Ambient, bInitialized, 0.8f);
	TestEqual(TEXT("Initialized saves keep their chosen value"), Ambient, 0.4f);
	float ClampedAmbient = -1.0f;
	bool bClampedInitialized = false;
	UASLocalSettingsSubsystem::InitializeAmbientVolume(ClampedAmbient, bClampedInitialized, 2.0f);
	TestEqual(TEXT("Configured default is clamped"), ClampedAmbient, 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmbientVolumeComputationTest,
	"ApocalypseSurvival.Audio.AmbientVolumeComputation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmbientVolumeComputationTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Master and ambient multiply"), UASLocalSettingsSubsystem::ComputeAmbientVolume(0.5f, 0.4f, false, 0.5f), 0.2f);
	TestEqual(TEXT("Disabled duck keeps full level"), UASLocalSettingsSubsystem::ComputeAmbientVolume(0.5f, 0.4f, false, 0.0f), 0.2f);
	TestEqual(TEXT("Duck scale multiplies"), UASLocalSettingsSubsystem::ComputeAmbientVolume(1.0f, 0.5f, true, 0.5f), 0.25f);
	TestEqual(TEXT("Duck scale clamps to one"), UASLocalSettingsSubsystem::ComputeAmbientVolume(1.0f, 1.0f, true, 3.0f), 1.0f);
	TestEqual(TEXT("Duck scale clamps to zero"), UASLocalSettingsSubsystem::ComputeAmbientVolume(1.0f, 1.0f, true, -1.0f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASAmbientVolumeViewModelTest,
	"ApocalypseSurvival.UI.SettingsViewModel.AmbientVolume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASAmbientVolumeViewModelTest::RunTest(const FString& Parameters)
{
	UASSettingsViewModel* Model = NewObject<UASSettingsViewModel>();
	FASSettingsValues Values;
	Values.AmbientVolume = 1.2f;
	Model->RefreshValues(Values);
	TestEqual(TEXT("Ambient volume clamps to one"), Model->GetSettingsValues().AmbientVolume, 1.0f);
	TestEqual(TEXT("Ambient percentage is formatted"), Model->GetAmbientVolumeText().ToString(), FString(TEXT("100%")));
	Values.AmbientVolume = -0.2f;
	Model->RefreshValues(Values);
	TestEqual(TEXT("Ambient volume clamps to zero"), Model->GetSettingsValues().AmbientVolume, 0.0f);
	TestEqual(TEXT("Zero ambient percentage is formatted"), Model->GetAmbientVolumeText().ToString(), FString(TEXT("0%")));
	return true;
}

#endif
