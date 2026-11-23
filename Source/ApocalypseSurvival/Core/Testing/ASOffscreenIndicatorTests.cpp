#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ASOffscreenIndicatorMath.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOffscreenIndicatorMathTest,
	"ApocalypseSurvival.OffscreenIndicator.EdgePlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOffscreenIndicatorMathTest::RunTest(const FString& Parameters)
{
	const FVector2D Viewport(1000.0f, 600.0f);
	FASOffscreenIndicatorMathResult Result = ASOffscreenIndicatorMath::Calculate(FVector2D(500.0f, 300.0f), false, Viewport, 20.0f);
	TestTrue(TEXT("Target inside the inset viewport is on screen"), Result.bIsOnScreen);
	TestTrue(TEXT("On-screen position is unchanged"), Result.ScreenPosition.Equals(FVector2D(500.0f, 300.0f)));

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(-100.0f, 300.0f), false, Viewport, 20.0f);
	TestFalse(TEXT("Left target is offscreen"), Result.bIsOnScreen);
	TestTrue(TEXT("Left target clamps to left margin"), FMath::IsNearlyEqual(Result.ScreenPosition.X, 20.0f, 0.01f));
	TestTrue(TEXT("Left arrow angle"), FMath::IsNearlyEqual(Result.AngleDegrees, -90.0f, 0.01f));

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(1200.0f, 300.0f), false, Viewport, 20.0f);
	TestTrue(TEXT("Right target clamps to right margin"), FMath::IsNearlyEqual(Result.ScreenPosition.X, 980.0f, 0.01f));
	TestTrue(TEXT("Right arrow angle"), FMath::IsNearlyEqual(Result.AngleDegrees, 90.0f, 0.01f));

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(500.0f, -100.0f), false, Viewport, 20.0f);
	TestTrue(TEXT("Top target clamps to top margin"), FMath::IsNearlyEqual(Result.ScreenPosition.Y, 20.0f, 0.01f));
	TestTrue(TEXT("Up arrow angle is zero"), FMath::IsNearlyEqual(Result.AngleDegrees, 0.0f, 0.01f));

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(500.0f, 800.0f), false, Viewport, 20.0f);
	TestTrue(TEXT("Bottom target clamps to bottom margin"), FMath::IsNearlyEqual(Result.ScreenPosition.Y, 580.0f, 0.01f));
	TestTrue(TEXT("Down arrow angle is 180 degrees"), FMath::IsNearlyEqual(FMath::Abs(Result.AngleDegrees), 180.0f, 0.01f));

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(1500.0f, -500.0f), false, Viewport, 20.0f);
	TestTrue(TEXT("Corner direction meets the inset rectangle"),
		FMath::IsNearlyEqual((Result.ScreenPosition.X - 500.0f) / (Result.ScreenPosition.Y - 300.0f), -1.25f, 0.01f));
	TestTrue(TEXT("Corner is inset from viewport bounds"), Result.ScreenPosition.X <= 980.0f && Result.ScreenPosition.Y >= 20.0f);

	Result = ASOffscreenIndicatorMath::Calculate(FVector2D(700.0f, 300.0f), true, Viewport, 20.0f);
	TestFalse(TEXT("Behind-camera target is never on screen"), Result.bIsOnScreen);
	TestTrue(TEXT("Behind-camera direction is reversed"), FMath::IsNearlyEqual(Result.ScreenPosition.X, 20.0f, 0.01f));
	TestTrue(TEXT("Behind-camera arrow points left"), FMath::IsNearlyEqual(Result.AngleDegrees, -90.0f, 0.01f));
	return true;
}

#endif
