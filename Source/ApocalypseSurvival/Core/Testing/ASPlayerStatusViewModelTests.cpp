#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ViewModels/ASPlayerStatusViewModel.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASPlayerStatusResourceTextTest,
	"ApocalypseSurvival.UI.PlayerStatus.ResourceTextHasNoDecimals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASPlayerStatusResourceTextTest::RunTest(const FString& Parameters)
{
	UASPlayerStatusViewModel* Model = NewObject<UASPlayerStatusViewModel>();
	Model->SetHealth(79.6f, 200.2f);
	Model->SetMana(33.4f, 100.6f);
	Model->SetStamina(12.3f, 50.0f);
	Model->SetExperience(40, 100);
	TestEqual(TEXT("Health text has no decimals"), Model->GetHealthText().ToString(), FString(TEXT("80 / 200")));
	TestEqual(TEXT("Mana text has no decimals"), Model->GetManaText().ToString(), FString(TEXT("33 / 101")));
	TestEqual(TEXT("Stamina text has no decimals"), Model->GetStaminaText().ToString(), FString(TEXT("12 / 50")));
	TestEqual(TEXT("Experience text is unchanged"), Model->GetExpText().ToString(), FString(TEXT("40 / 100")));
	return true;
}

#endif
