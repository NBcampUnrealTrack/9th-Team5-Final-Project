#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/SubsystemCollection.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBrightnessSettingsTest,
	"ApocalypseSurvival.Settings.BrightnessAndUnfocusedMute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBrightnessSettingsTest::RunTest(const FString& Parameters)
{
	UASLocalSettingsSaveGame* Settings = NewObject<UASLocalSettingsSaveGame>();
	TestEqual(TEXT("Brightness defaults to 100 percent"), Settings->Brightness, 1.0f);
	TestTrue(TEXT("Unfocused mute defaults on"), Settings->bMuteWhenUnfocused);
	Settings->Brightness = 1.3f;
	Settings->bMuteWhenUnfocused = false;
	TArray<uint8> Data;
	if (!TestTrue(TEXT("Serialize"), UGameplayStatics::SaveGameToMemory(Settings, Data))) return false;
	const UASLocalSettingsSaveGame* Loaded = Cast<UASLocalSettingsSaveGame>(UGameplayStatics::LoadGameFromMemory(Data));
	if (!TestNotNull(TEXT("Restore"), Loaded)) return false;
	TestEqual(TEXT("Brightness restored"), Loaded->Brightness, 1.3f);
	TestFalse(TEXT("Unfocused mute restored"), Loaded->bMuteWhenUnfocused);

	TestEqual(TEXT("Default brightness keeps engine gamma"), UASLocalSettingsSubsystem::BrightnessToDisplayGamma(1.0f), 2.2f);
	TestEqual(TEXT("Brighter raises gamma"), UASLocalSettingsSubsystem::BrightnessToDisplayGamma(1.5f), 2.7f);
	TestEqual(TEXT("Darker lowers gamma"), UASLocalSettingsSubsystem::BrightnessToDisplayGamma(0.5f), 1.7f);
	TestEqual(TEXT("Brightness clamps high"), UASLocalSettingsSubsystem::BrightnessToDisplayGamma(9.0f), 2.7f);
	TestEqual(TEXT("Brightness clamps low"), UASLocalSettingsSubsystem::BrightnessToDisplayGamma(-1.0f), 1.7f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKeyBindingLabelsTest,
	"ApocalypseSurvival.Settings.KeyBindingLabels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKeyBindingLabelsTest::RunTest(const FString& Parameters)
{
	const UASFrontendSettings* Frontend = GetDefault<UASFrontendSettings>();
	TestEqual(TEXT("Stop has a Korean label"), Frontend->FindKeyBindingLabel(TEXT("Stop")).ToString(), FString(TEXT("정지")));
	TestEqual(TEXT("Quick slot label"), Frontend->FindKeyBindingLabel(TEXT("QuickSlot10")).ToString(), FString(TEXT("퀵슬롯 10")));
	TestTrue(TEXT("Unknown actions have no label"), Frontend->FindKeyBindingLabel(TEXT("NoSuchAction")).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMonitorSelectionTest,
	"ApocalypseSurvival.Settings.MonitorSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMonitorSelectionTest::RunTest(const FString& Parameters)
{
	const auto MakeMonitor = [](const int32 Left, const int32 Right, const bool bPrimary)
	{
		FMonitorInfo Monitor;
		Monitor.bIsPrimary = bPrimary;
		Monitor.DisplayRect = FPlatformRect(Left, 0, Right, 1080);
		return Monitor;
	};
	TArray<FMonitorInfo> Monitors;
	Monitors.Add(MakeMonitor(0, 1920, true));
	Monitors.Add(MakeMonitor(1920, 3840, false));
	TestEqual(TEXT("Point on primary"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(Monitors, FIntPoint(100, 100)), 0);
	TestEqual(TEXT("Point on secondary"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(Monitors, FIntPoint(2500, 500)), 1);
	TestEqual(TEXT("Shared edge belongs to the right monitor"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(Monitors, FIntPoint(1920, 0)), 1);
	TestEqual(TEXT("Outside falls back to primary"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(Monitors, FIntPoint(-5000, 9000)), 0);
	TestEqual(TEXT("No monitors"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(TArray<FMonitorInfo>(), FIntPoint(0, 0)), static_cast<int32>(INDEX_NONE));
	TArray<FMonitorInfo> NoPrimary;
	NoPrimary.Add(MakeMonitor(0, 1920, false));
	TestEqual(TEXT("Outside without primary"), UASLocalSettingsSubsystem::FindMonitorIndexForPoint(NoPrimary, FIntPoint(5000, 0)), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Primary label"), UASLocalSettingsSubsystem::MakeMonitorLabel(Monitors[0], 1), FString(TEXT("모니터 2 (주) (1920 x 1080)")));
	TestEqual(TEXT("Secondary label"), UASLocalSettingsSubsystem::MakeMonitorLabel(Monitors[1], 1), FString(TEXT("모니터 2 (1920 x 1080)")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLocalSettingsDeferredSaveTest,
	"ApocalypseSurvival.Settings.LocalSettings.DeferredSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLocalSettingsDeferredSaveTest::RunTest(const FString& Parameters)
{
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	const int32 TestControllerId = static_cast<int32>(GetTypeHash(FGuid::NewGuid()) & MAX_int32);
	LocalPlayer->SetControllerId(TestControllerId);
	if (!TestTrue(TEXT("The test uses its own controller ID"), TestControllerId > 0 && LocalPlayer->GetControllerId() == TestControllerId)) return false;

	UASLocalSettingsSubsystem* Settings = NewObject<UASLocalSettingsSubsystem>(LocalPlayer);
	const FString Slot = Settings->GetSaveSlot();
	if (!TestFalse(TEXT("The test slot is unused"), UGameplayStatics::DoesSaveGameExist(Slot, 0))) return false;

	FSubsystemCollection<UASLocalSettingsSubsystem> Collection;
	Settings->Initialize(Collection);
	ON_SCOPE_EXIT
	{
		Settings->Deinitialize();
		UGameplayStatics::DeleteGameInSlot(Slot, 0);
	};

	const auto ReadSave = [&Slot]()
	{
		return Cast<UASLocalSettingsSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	};
	const UASLocalSettingsSaveGame* Initial = ReadSave();
	if (!TestNotNull(TEXT("Initial settings are saved"), Initial)) return false;

	const float MasterVolume = FMath::IsNearlyZero(Initial->MasterVolume) ? 1.0f : 0.0f;
	const float BGMVolume = FMath::IsNearlyZero(Initial->BGMVolume) ? 1.0f : 0.0f;
	const float SFXVolume = FMath::IsNearlyZero(Initial->SFXVolume) ? 1.0f : 0.0f;
	const float AmbientVolume = FMath::IsNearlyZero(Initial->AmbientVolume) ? 1.0f : 0.0f;
	const float ScrollSpeed = UASLocalSettingsSubsystem::MaxCameraScrollSpeed;
	const float Brightness = UASLocalSettingsSubsystem::MinBrightness;
	Settings->SetMasterVolume(MasterVolume, false);
	Settings->SetBGMVolume(BGMVolume, false);
	Settings->SetSFXVolume(SFXVolume, false);
	Settings->SetAmbientVolume(AmbientVolume, false);
	Settings->SetCameraScrollSpeed(ScrollSpeed, false);
	Settings->SetBrightness(Brightness, false);

	TestEqual(TEXT("Master volume is available during preview"), Settings->GetMasterVolume(), MasterVolume);
	TestEqual(TEXT("BGM volume is available during preview"), Settings->GetBGMVolume(), BGMVolume);
	TestEqual(TEXT("SFX volume is available during preview"), Settings->GetSFXVolume(), SFXVolume);
	TestEqual(TEXT("Ambient volume is available during preview"), Settings->GetAmbientVolume(), AmbientVolume);
	TestEqual(TEXT("Camera scroll speed is available during preview"), Settings->GetCameraScrollSpeed(), ScrollSpeed);
	TestEqual(TEXT("Brightness is available during preview"), Settings->GetBrightness(), Brightness);

	const UASLocalSettingsSaveGame* DuringPreview = ReadSave();
	if (!TestNotNull(TEXT("The existing save is readable during preview"), DuringPreview)) return false;
	TestEqual(TEXT("Saved master volume is unchanged during preview"), DuringPreview->MasterVolume, Initial->MasterVolume);
	TestEqual(TEXT("Saved BGM volume is unchanged during preview"), DuringPreview->BGMVolume, Initial->BGMVolume);
	TestEqual(TEXT("Saved SFX volume is unchanged during preview"), DuringPreview->SFXVolume, Initial->SFXVolume);
	TestEqual(TEXT("Saved ambient volume is unchanged during preview"), DuringPreview->AmbientVolume, Initial->AmbientVolume);
	TestEqual(TEXT("Saved camera speed is unchanged during preview"), DuringPreview->CameraScrollSpeed, Initial->CameraScrollSpeed);
	TestEqual(TEXT("Saved brightness is unchanged during preview"), DuringPreview->Brightness, Initial->Brightness);

	Settings->FlushSettings();
	const UASLocalSettingsSaveGame* Flushed = ReadSave();
	if (!TestNotNull(TEXT("Flushed settings are readable"), Flushed)) return false;
	TestEqual(TEXT("Flushed master volume"), Flushed->MasterVolume, MasterVolume);
	TestEqual(TEXT("Flushed BGM volume"), Flushed->BGMVolume, BGMVolume);
	TestEqual(TEXT("Flushed SFX volume"), Flushed->SFXVolume, SFXVolume);
	TestEqual(TEXT("Flushed ambient volume"), Flushed->AmbientVolume, AmbientVolume);
	TestEqual(TEXT("Flushed camera scroll speed"), Flushed->CameraScrollSpeed, ScrollSpeed);
	TestEqual(TEXT("Flushed brightness"), Flushed->Brightness, Brightness);

	Settings->SetMasterVolume(Initial->MasterVolume);
	const UASLocalSettingsSaveGame* SavedImmediately = ReadSave();
	if (!TestNotNull(TEXT("The default setter saves immediately"), SavedImmediately)) return false;
	TestEqual(TEXT("The default setter saves the new value"), SavedImmediately->MasterVolume, Initial->MasterVolume);
	return true;
}

#endif
