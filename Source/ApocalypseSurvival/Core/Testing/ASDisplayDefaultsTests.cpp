#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Settings/ASDisplayDefaultsSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDisplayDefaultsPickSupportedResolutionTest,
	"ApocalypseSurvival.Settings.DisplayDefaults.PickSupportedResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDisplayDefaultsPickSupportedResolutionTest::RunTest(const FString& Parameters)
{
	const TArray<FIntPoint> Supported = {
		FIntPoint(1280, 720), FIntPoint(1600, 900), FIntPoint(1920, 1080), FIntPoint(2560, 1440)
	};
	TestEqual(TEXT("Exact match is kept"), UASDisplayDefaultsSettings::PickSupportedResolution(FIntPoint(1920, 1080), Supported), FIntPoint(1920, 1080));
	TestEqual(TEXT("Largest resolution no larger in either dimension is selected"),
		UASDisplayDefaultsSettings::PickSupportedResolution(FIntPoint(2000, 1200), Supported), FIntPoint(1920, 1080));
	TestEqual(TEXT("When all supported resolutions are larger, the smallest is selected"),
		UASDisplayDefaultsSettings::PickSupportedResolution(FIntPoint(800, 600), Supported), FIntPoint(1280, 720));
	TestEqual(TEXT("An empty supported list keeps the desired resolution"),
		UASDisplayDefaultsSettings::PickSupportedResolution(FIntPoint(1366, 768), {}), FIntPoint(1366, 768));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDisplayDefaultsBuildResolutionListTest,
	"ApocalypseSurvival.Settings.DisplayDefaults.BuildResolutionList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDisplayDefaultsBuildResolutionListTest::RunTest(const FString& Parameters)
{
	const TArray<FIntPoint> Result = UASDisplayDefaultsSettings::BuildResolutionList({
		FIntPoint(1920, 1080), FIntPoint(1280, 720), FIntPoint(1920, 1080), FIntPoint(0, 720), FIntPoint(1600, 0)
	}, FIntPoint(1366, 768));
	const TArray<FIntPoint> Expected = { FIntPoint(1280, 720), FIntPoint(1366, 768), FIntPoint(1920, 1080) };
	TestEqual(TEXT("Invalid and duplicate options are removed, current resolution is added, and results are sorted"), Result.Num(), Expected.Num());
	for (int32 Index = 0; Index < FMath::Min(Result.Num(), Expected.Num()); ++Index)
		TestEqual(FString::Printf(TEXT("Sorted resolution %d"), Index), Result[Index], Expected[Index]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDisplayDefaultsCodeDefaultsTest,
	"ApocalypseSurvival.Settings.DisplayDefaults.CodeDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDisplayDefaultsCodeDefaultsTest::RunTest(const FString& Parameters)
{
	const UASDisplayDefaultsSettings* Settings = GetDefault<UASDisplayDefaultsSettings>();
	TestFalse(TEXT("First-run display defaults are disabled in code"), Settings->bApplyOnFirstRun);
	TestEqual(TEXT("Code defaults retain four resolution options"), Settings->ResolutionOptions.Num(), 4);
	TestEqual(TEXT("First resolution matches the existing options"), Settings->ResolutionOptions[0], FIntPoint(1280, 720));
	TestEqual(TEXT("Second resolution matches the existing options"), Settings->ResolutionOptions[1], FIntPoint(1600, 900));
	TestEqual(TEXT("Third resolution matches the existing options"), Settings->ResolutionOptions[2], FIntPoint(1920, 1080));
	TestEqual(TEXT("Fourth resolution matches the existing options"), Settings->ResolutionOptions[3], FIntPoint(2560, 1440));
	return true;
}

#endif
