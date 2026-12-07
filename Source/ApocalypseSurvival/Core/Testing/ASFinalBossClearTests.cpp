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

#endif
