#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASGraphicsPresetSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGraphicsPresetCodeDefaultsTest,
	"ApocalypseSurvival.Settings.GraphicsPreset.CodeDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGraphicsPresetCodeDefaultsTest::RunTest(const FString& Parameters)
{
	const UASGraphicsPresetSettings* Settings = GetDefault<UASGraphicsPresetSettings>();
	const TArray<FASGraphicsPreset>& Presets = Settings->Presets;
	TestEqual(TEXT("Four built-in presets"), Presets.Num(), 4);
	TestTrue(TEXT("Default preset index is valid"), Presets.IsValidIndex(Settings->DefaultPresetIndex));
	TestEqual(TEXT("Default preset is High"), Settings->DefaultPresetIndex, 2);
	for (int32 Index = 0; Index < Presets.Num(); ++Index)
	{
		const FASGraphicsPreset& Preset = Presets[Index];
		TestEqual(TEXT("Preset shadow uses its standard level"), Preset.Shadow, Index);
		TestEqual(TEXT("Preset texture uses its standard level"), Preset.Texture, Index);
		TestEqual(TEXT("Preset effects use its standard level"), Preset.Effects, Index);
		TestEqual(TEXT("Preset anti-aliasing uses its standard level"), Preset.AntiAliasing, Index);
		TestEqual(TEXT("Preset global illumination uses its standard level"), Preset.GlobalIllumination, Index);
		TestEqual(TEXT("Preset reflection uses its standard level"), Preset.Reflection, Index);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGraphicsPresetFindMatchingTest,
	"ApocalypseSurvival.Settings.GraphicsPreset.FindMatching",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGraphicsPresetFindMatchingTest::RunTest(const FString& Parameters)
{
	const TArray<FASGraphicsPreset>& Presets = GetDefault<UASGraphicsPresetSettings>()->Presets;
	if (!TestTrue(TEXT("High preset exists"), Presets.IsValidIndex(2))) return false;
	FASGraphicsPreset Current = Presets[2];
	TestEqual(TEXT("Matching values return the first preset index"), UASGraphicsPresetSettings::FindMatchingPreset(Presets, Current), 2);
	Current.Reflection = 3;
	TestEqual(TEXT("Different values have no matching preset"), UASGraphicsPresetSettings::FindMatchingPreset(Presets, Current), INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASGraphicsPresetClampTest,
	"ApocalypseSurvival.Settings.GraphicsPreset.Clamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASGraphicsPresetClampTest::RunTest(const FString& Parameters)
{
	FASGraphicsPreset Preset;
	Preset.Shadow = -1;
	Preset.Texture = 5;
	Preset.Effects = 1;
	Preset.AntiAliasing = 8;
	Preset.GlobalIllumination = -4;
	Preset.Reflection = 4;
	Preset = UASGraphicsPresetSettings::ClampPreset(Preset);
	TestEqual(TEXT("Shadow clamps to zero"), Preset.Shadow, 0);
	TestEqual(TEXT("Texture clamps to three"), Preset.Texture, 3);
	TestEqual(TEXT("Effects stays in range"), Preset.Effects, 1);
	TestEqual(TEXT("Anti-aliasing clamps to three"), Preset.AntiAliasing, 3);
	TestEqual(TEXT("Global illumination clamps to zero"), Preset.GlobalIllumination, 0);
	TestEqual(TEXT("Legacy cinematic reflection clamps to three"), Preset.Reflection, 3);
	return true;
}

#endif
