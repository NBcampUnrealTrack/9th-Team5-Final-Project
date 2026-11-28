#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ASBossHealthBarWidget.h"
#include "Core/UI/ViewModels/ASBossHealthBarViewModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossGuardBandCalculationTest,
	"ApocalypseSurvival.BossHealthBar.GuardBand.Calculation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossGuardBandCalculationTest::RunTest(const FString& Parameters)
{
	float Start = -1.0f;
	float End = -1.0f;
	TestTrue(TEXT("Guard band spans the break line to current health"),
		UASBossHealthBarViewModel::ComputeGuardBand(true, 0.4f, 0.75f, Start, End));
	TestTrue(TEXT("Break line is the left edge"), FMath::IsNearlyEqual(Start, 0.4f));
	TestTrue(TEXT("Current health is the right edge"), FMath::IsNearlyEqual(End, 0.75f));

	TestFalse(TEXT("No band when not guarding"),
		UASBossHealthBarViewModel::ComputeGuardBand(false, 0.0f, 0.75f, Start, End));
	TestTrue(TEXT("Zero break fill is valid while guarding"),
		UASBossHealthBarViewModel::ComputeGuardBand(true, 0.0f, 0.75f, Start, End));
	TestFalse(TEXT("Band disappears when health reaches the break line"),
		UASBossHealthBarViewModel::ComputeGuardBand(true, 0.4f, 0.4f, Start, End));
	TestFalse(TEXT("Band disappears when health falls below the break line"),
		UASBossHealthBarViewModel::ComputeGuardBand(true, 0.4f, 0.3f, Start, End));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossGuardBandTransformTest,
	"ApocalypseSurvival.BossHealthBar.GuardBand.Transform",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossGuardBandTransformTest::RunTest(const FString& Parameters)
{
	float TranslationX = -1.0f;
	float ScaleX = -1.0f;
	TestTrue(TEXT("Band transform matches bar fraction and natural width"),
		UASBossHealthBarWidget::CalculateGuardBandTransform(200.0f, 50.0f, 0.25f, 0.75f, TranslationX, ScaleX));
	TestTrue(TEXT("Band begins at its break fraction"), FMath::IsNearlyEqual(TranslationX, 50.0f));
	TestTrue(TEXT("Band scales to the displayed interval"), FMath::IsNearlyEqual(ScaleX, 2.0f));
	TestFalse(TEXT("Zero bar width is invalid"),
		UASBossHealthBarWidget::CalculateGuardBandTransform(0.0f, 50.0f, 0.25f, 0.75f, TranslationX, ScaleX));
	TestFalse(TEXT("Zero natural width is invalid"),
		UASBossHealthBarWidget::CalculateGuardBandTransform(200.0f, 0.0f, 0.25f, 0.75f, TranslationX, ScaleX));
	TestFalse(TEXT("Empty interval is invalid"),
		UASBossHealthBarWidget::CalculateGuardBandTransform(200.0f, 50.0f, 0.75f, 0.75f, TranslationX, ScaleX));
	return true;
}

#endif
