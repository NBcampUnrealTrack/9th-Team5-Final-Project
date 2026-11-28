#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ASBossHealthBarWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossHealthBarPhaseMarkerTest,
	"ApocalypseSurvival.BossHealthBar.PhaseMarker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossHealthBarPhaseMarkerTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Marker is centered on the 50 percent threshold"),
		FMath::IsNearlyEqual(UASBossHealthBarWidget::CalculatePhaseMarkerX(200.0f, 4.0f, 0.5f), 98.0f));
	TestTrue(TEXT("Zero width geometry defers marker placement"),
		FMath::IsNearlyZero(UASBossHealthBarWidget::CalculatePhaseMarkerX(0.0f, 4.0f, 0.5f)));
	TestTrue(TEXT("Zero marker width uses the threshold coordinate"),
		FMath::IsNearlyEqual(UASBossHealthBarWidget::CalculatePhaseMarkerX(200.0f, 0.0f, 0.5f), 100.0f));
	return true;
}

#endif
