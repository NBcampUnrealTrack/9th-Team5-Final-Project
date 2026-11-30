#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Combat/ASDamageNumberTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDamageNumberRoundingTest,
	"ApocalypseSurvival.Combat.DamageNumber.Rounding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDamageNumberRoundingTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("0.4 is shown as at least 1"), RoundDamageForDisplay(0.4f), 1);
	TestEqual(TEXT("0.5 rounds up"), RoundDamageForDisplay(0.5f), 1);
	TestEqual(TEXT("0.6 rounds up"), RoundDamageForDisplay(0.6f), 1);
	TestEqual(TEXT("Tiny positive damage is shown as 1"), RoundDamageForDisplay(0.0001f), 1);
	TestEqual(TEXT("12.4 rounds down"), RoundDamageForDisplay(12.4f), 12);
	TestEqual(TEXT("12.5 rounds up"), RoundDamageForDisplay(12.5f), 13);
	TestEqual(TEXT("12.6 rounds up"), RoundDamageForDisplay(12.6f), 13);
	TestEqual(TEXT("Zero stays zero"), RoundDamageForDisplay(0.0f), 0);
	TestEqual(TEXT("Negative -0.4 rounds to 0"), RoundDamageForDisplay(-0.4f), 0);
	TestEqual(TEXT("Negative -3.6 rounds to -4"), RoundDamageForDisplay(-3.6f), -4);
	TestEqual(TEXT("Large values round correctly"), RoundDamageForDisplay(123456.7f), 123457);
	return true;
}

#endif
