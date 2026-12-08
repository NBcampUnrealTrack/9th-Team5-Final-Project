#if WITH_DEV_AUTOMATION_TESTS

#include "Core/UI/Settings/ASKeyDisplayNames.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASKeyDisplayNamesTest, "ApocalypseSurvival.UI.KeyDisplayNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASKeyDisplayNamesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Left mouse button uses the Korean name"), FASKeyDisplayNames::GetKeyDisplayName(EKeys::LeftMouseButton).ToString(), FString(TEXT("마우스 왼쪽")));
	TestEqual(TEXT("Space bar uses the Korean name"), FASKeyDisplayNames::GetKeyDisplayName(EKeys::SpaceBar).ToString(), FString(TEXT("스페이스")));
	TestEqual(TEXT("Left Shift uses the Korean name"), FASKeyDisplayNames::GetKeyDisplayName(EKeys::LeftShift).ToString(), FString(TEXT("왼쪽 Shift")));
	TestEqual(TEXT("Unlisted keys use the engine name"), FASKeyDisplayNames::GetKeyDisplayName(EKeys::F5).ToString(), EKeys::F5.GetDisplayName().ToString());
	return true;
}

#endif
