#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Core/Framework/ASMoveCursorSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMoveCursorFadeTest, "ApocalypseSurvival.MoveCursor.Fade",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FASMoveCursorFadeTest::RunTest(const FString& Parameters)
{
	using S = UASMoveCursorSettings;
	TestEqual(TEXT("opaque before delay"), S::ComputeFadeOpacity(0.2f, 0.4f, 1.0f, 0.0f, false), 1.0f);
	TestEqual(TEXT("linear midpoint"), S::ComputeFadeOpacity(0.9f, 0.4f, 1.0f, 0.0f, false), 0.5f);
	TestEqual(TEXT("smooth midpoint"), S::ComputeFadeOpacity(0.9f, 0.4f, 1.0f, 0.0f, true), 0.5f);
	TestTrue(TEXT("smooth starts slower than linear"),
		S::ComputeFadeOpacity(0.5f, 0.4f, 1.0f, 0.0f, true) > S::ComputeFadeOpacity(0.5f, 0.4f, 1.0f, 0.0f, false));
	TestEqual(TEXT("transparent at end"), S::ComputeFadeOpacity(1.4f, 0.4f, 1.0f, 0.0f, true), 0.0f);
	TestEqual(TEXT("stays at min after end"), S::ComputeFadeOpacity(5.0f, 0.4f, 1.0f, 0.25f, false), 0.25f);
	TestEqual(TEXT("zero duration does not divide by zero"), S::ComputeFadeOpacity(1.0f, 0.4f, 0.0f, 0.0f, false), 0.0f);
	return true;
}

#endif
