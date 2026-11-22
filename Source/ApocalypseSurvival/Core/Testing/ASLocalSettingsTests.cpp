#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Kismet/GameplayStatics.h"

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

#endif
