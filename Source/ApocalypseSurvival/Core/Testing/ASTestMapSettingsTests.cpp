#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Framework/ASGameMode.h"
#include "Core/Settings/ASTestMapSettings.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASTestMapBossNightDayTest, "ApocalypseSurvival.TestMap.BossNightStartDay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASTestMapBossNightDayTest::RunTest(const FString& Parameters)
{
	const UASTestMapSettings* Settings = GetDefault<UASTestMapSettings>();
	int32 Day = 0;
	TestTrue(TEXT("The humanoid boss test map starts on a boss night"),
		Settings->FindBossNightStartDay(TEXT("L_BossHumanoid_Test"), Day));
	TestFalse(TEXT("Other maps keep the normal day-one start"),
		Settings->FindBossNightStartDay(TEXT("Map_Ruins3"), Day));

	const AASGameMode* Defaults = GetDefault<AASGameMode>();
	Settings->FindBossNightStartDay(TEXT("L_BossHumanoid_Test"), Day);
	TestTrue(TEXT("The configured day is a boss day"), Defaults->IsBossDay(Day));
	TestTrue(TEXT("The configured day resolves to a boss class"), !Defaults->GetBossClassForDay(Day).IsNull());
	return true;
}

#endif
