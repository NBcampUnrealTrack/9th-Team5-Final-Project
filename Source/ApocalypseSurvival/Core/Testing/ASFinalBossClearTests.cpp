#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASGameMode.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASFinalBossClearDelayTest,
	"ApocalypseSurvival.GameFlow.FinalBossClearDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASFinalBossClearDelayTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("No montage clears immediately"), AASGameMode::ComputeFinalBossClearDelay(0.0f, 0.5f, 15.0f), 0.0f);
	TestEqual(TEXT("Negative length clears immediately"), AASGameMode::ComputeFinalBossClearDelay(-2.0f, 0.5f, 15.0f), 0.0f);
	TestEqual(TEXT("Non-finite length clears immediately"), AASGameMode::ComputeFinalBossClearDelay(NAN, 0.5f, 15.0f), 0.0f);
	TestEqual(TEXT("Montage length plus padding"), AASGameMode::ComputeFinalBossClearDelay(4.0f, 0.5f, 15.0f), 4.5f);
	TestEqual(TEXT("Negative padding is ignored"), AASGameMode::ComputeFinalBossClearDelay(4.0f, -3.0f, 15.0f), 4.0f);
	TestEqual(TEXT("Delay is capped by the max wait"), AASGameMode::ComputeFinalBossClearDelay(40.0f, 0.5f, 15.0f), 15.0f);
	TestEqual(TEXT("Zero max wait clears immediately"), AASGameMode::ComputeFinalBossClearDelay(4.0f, 0.5f, 0.0f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossDeathCameraBlendTest,
	"ApocalypseSurvival.GameFlow.BossDeathCameraBlend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossDeathCameraBlendTest::RunTest(const FString& Parameters)
{
	using C = UASHumanoidBossPhaseComponent;
	TestEqual(TEXT("Starts at zero"), C::ComputeDeathCameraBlend(0.0f, 0.75f), 0.0f);
	TestEqual(TEXT("Rises linearly"), C::ComputeDeathCameraBlend(0.375f, 0.75f), 0.5f);
	TestEqual(TEXT("Reaches one"), C::ComputeDeathCameraBlend(0.75f, 0.75f), 1.0f);
	TestEqual(TEXT("Holds at one afterwards"), C::ComputeDeathCameraBlend(30.0f, 0.75f), 1.0f);
	TestEqual(TEXT("Zero blend time snaps"), C::ComputeDeathCameraBlend(0.1f, 0.0f), 1.0f);
	TestEqual(TEXT("Negative elapsed is zero"), C::ComputeDeathCameraBlend(-1.0f, 0.75f), 0.0f);
	TestEqual(TEXT("NaN is zero"), C::ComputeDeathCameraBlend(NAN, 0.75f), 0.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpawnFailureNoDefeatTest,
	"ApocalypseSurvival.GameFlow.BossSpawnFailureNoDefeat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpawnFailureNoDefeatTest::RunTest(const FString& Parameters)
{
	TestFalse(TEXT("Boss never spawned: no defeat"), AASGameMode::ShouldFailRunOnNightEnd(true, false, false));
	TestTrue(TEXT("Boss spawned but alive at night end: defeat"), AASGameMode::ShouldFailRunOnNightEnd(true, false, true));
	TestFalse(TEXT("Boss defeated: no defeat"), AASGameMode::ShouldFailRunOnNightEnd(true, true, true));
	TestFalse(TEXT("Non-boss night: no defeat"), AASGameMode::ShouldFailRunOnNightEnd(false, false, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpawnDistanceScaleTest,
	"ApocalypseSurvival.GameFlow.BossSpawnDistanceScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpawnDistanceScaleTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("First attempt uses the base range"), AASGameMode::ComputeBossSpawnDistanceScale(1, 0.5f, 6.0f), 1.0f);
	TestEqual(TEXT("Each retry widens the range"), AASGameMode::ComputeBossSpawnDistanceScale(3, 0.5f, 6.0f), 2.0f);
	TestEqual(TEXT("Scale stops at the cap"), AASGameMode::ComputeBossSpawnDistanceScale(100, 0.5f, 6.0f), 6.0f);
	TestEqual(TEXT("Zero growth never widens"), AASGameMode::ComputeBossSpawnDistanceScale(10, 0.0f, 6.0f), 1.0f);
	TestEqual(TEXT("Attempt 0 is the base range"), AASGameMode::ComputeBossSpawnDistanceScale(0, 0.5f, 6.0f), 1.0f);
	TestEqual(TEXT("Cap below 1 is treated as 1"), AASGameMode::ComputeBossSpawnDistanceScale(5, 0.5f, 0.2f), 1.0f);
	return true;
}

#endif
