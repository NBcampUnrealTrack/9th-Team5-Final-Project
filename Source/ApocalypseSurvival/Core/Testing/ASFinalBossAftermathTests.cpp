#if WITH_DEV_AUTOMATION_TESTS

#include <limits>
#include "Misc/AutomationTest.h"
#include "Core/Framework/ASGameMode.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASFinalBossAftermathDelayTest,
	"ApocalypseSurvival.GameFlow.FinalBossAftermathDelay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASFinalBossAftermathDelayTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Zero random value gives no delay"), AASGameMode::ComputePurgeDeathDelay(0.0f, 1.0f), 0.0f);
	TestEqual(TEXT("One random value gives max delay"), AASGameMode::ComputePurgeDeathDelay(1.0f, 1.0f), 1.0f);
	TestEqual(TEXT("Midpoint gives half delay"), AASGameMode::ComputePurgeDeathDelay(0.5f, 1.0f), 0.5f);
	TestEqual(TEXT("Zero max delay gives no delay"), AASGameMode::ComputePurgeDeathDelay(0.5f, 0.0f), 0.0f);
	TestEqual(TEXT("Negative max delay gives no delay"), AASGameMode::ComputePurgeDeathDelay(0.5f, -1.0f), 0.0f);
	TestEqual(TEXT("NaN random value gives no delay"), AASGameMode::ComputePurgeDeathDelay(NAN, 1.0f), 0.0f);
	TestEqual(TEXT("Infinite max delay gives no delay"), AASGameMode::ComputePurgeDeathDelay(0.5f, std::numeric_limits<float>::infinity()), 0.0f);
	TestEqual(TEXT("Random values are clamped"), AASGameMode::ComputePurgeDeathDelay(2.0f, 1.0f), 1.0f);
	return true;
}

#endif
