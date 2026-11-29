#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Characters/Player/ASOverheadActivityComponent.h"
#include "Characters/Player/ASOverheadActivitySettings.h"
#include "Characters/Player/UI/ViewModels/ASOverheadActivityViewModel.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOverheadActivityViewModelTest,
	"ApocalypseSurvival.OverheadActivity.ViewModelMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOverheadActivityViewModelTest::RunTest(const FString& Parameters)
{
	UASOverheadActivityViewModel* ViewModel = NewObject<UASOverheadActivityViewModel>();
	UTexture2D* Icon = NewObject<UTexture2D>();
	if (!TestNotNull(TEXT("ViewModel"), ViewModel) || !TestNotNull(TEXT("Icon"), Icon)) return false;

	ViewModel->SetActivity(EASOverheadActivity::Inventory, Icon, 0.f);
	TestEqual(TEXT("Inventory activity keeps its icon"), ViewModel->GetIcon(), Icon);
	TestTrue(TEXT("Icon is visible"), ViewModel->GetIsVisible());
	ViewModel->AdvanceFade(0.1f);
	TestEqual(TEXT("Immediate fade reaches full alpha"), ViewModel->GetAlpha(), 1.f);

	ViewModel->SetActivity(EASOverheadActivity::Crafting, Icon, 0.f);
	TestEqual(TEXT("Crafting activity keeps its icon"), ViewModel->GetIcon(), Icon);
	ViewModel->SetActivity(EASOverheadActivity::None, nullptr, 0.f);
	ViewModel->SetActivity(EASOverheadActivity::Inventory, Icon, .2f);
	ViewModel->AdvanceFade(.1f);
	TestTrue(TEXT("Fade-in advances alpha"), FMath::IsNearlyEqual(ViewModel->GetAlpha(), .5f));
	ViewModel->SetActivity(EASOverheadActivity::None, nullptr, .2f);
	TestEqual(TEXT("Fade-out retains the current icon"), ViewModel->GetIcon(), Icon);
	TestEqual(TEXT("Fade-out retains the displayed activity"), ViewModel->GetDisplayedActivity(), EASOverheadActivity::Inventory);
	ViewModel->AdvanceFade(.2f);
	TestFalse(TEXT("Fade-out hides after alpha reaches zero"), ViewModel->GetIsVisible());
	TestEqual(TEXT("Displayed activity clears after fade-out"), ViewModel->GetDisplayedActivity(), EASOverheadActivity::None);
	ViewModel->SetActivity(EASOverheadActivity::None, Icon, 0.f);
	TestNull(TEXT("None clears its icon"), ViewModel->GetIcon());
	TestFalse(TEXT("None hides the icon"), ViewModel->GetIsVisible());
	ViewModel->SetActivity(EASOverheadActivity::Inventory, nullptr, 0.f);
	TestNull(TEXT("Missing texture leaves the icon empty"), ViewModel->GetIcon());
	TestTrue(TEXT("Layered widgets stay visible without a texture"), ViewModel->GetIsVisible());
	TestEqual(TEXT("Displayed activity follows the activity"), ViewModel->GetDisplayedActivity(), EASOverheadActivity::Inventory);
	TestTrue(TEXT("Inventory layer is shown"), ViewModel->GetShowInventory());
	TestFalse(TEXT("Crafting layer is hidden"), ViewModel->GetShowCrafting());
	ViewModel->SetActivity(EASOverheadActivity::Crafting, nullptr, 0.f);
	TestFalse(TEXT("Inventory layer is hidden for crafting"), ViewModel->GetShowInventory());
	TestTrue(TEXT("Crafting layer is shown"), ViewModel->GetShowCrafting());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOverheadActivityServerStateTest,
	"ApocalypseSurvival.OverheadActivity.ServerStateTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOverheadActivityServerStateTest::RunTest(const FString& Parameters)
{
	AActor* Owner = NewObject<AActor>();
	UASOverheadActivityComponent* Component = NewObject<UASOverheadActivityComponent>(Owner);
	if (!TestNotNull(TEXT("Component"), Component)) return false;

	Component->ServerSetActivity(EASOverheadActivity::Inventory);
	TestEqual(TEXT("Server accepts inventory"), Component->GetActivity(), EASOverheadActivity::Inventory);
	Component->ServerSetActivity(EASOverheadActivity::Crafting);
	TestEqual(TEXT("Server transitions directly to crafting"), Component->GetActivity(), EASOverheadActivity::Crafting);
	Component->ClearActivity();
	TestEqual(TEXT("ClearActivity resets state"), Component->GetActivity(), EASOverheadActivity::None);
	Component->ServerSetActivity(static_cast<EASOverheadActivity>(255));
	TestEqual(TEXT("Unknown enum is sanitized to None"), Component->GetActivity(), EASOverheadActivity::None);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOverheadActivitySettingsTest,
	"ApocalypseSurvival.OverheadActivity.SettingsDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOverheadActivitySettingsTest::RunTest(const FString& Parameters)
{
	const UASOverheadActivitySettings* Settings = GetDefault<UASOverheadActivitySettings>();
	if (!TestNotNull(TEXT("Settings"), Settings)) return false;
	TestEqual(TEXT("Default icon size"), Settings->IconSize, 40.f);
	TestEqual(TEXT("Default head offset"), Settings->HeightAboveHead, 30.f);
	TestEqual(TEXT("Default maximum distance"), Settings->MaxVisibleDistance, 2500.f);
	TestEqual(TEXT("Default fade duration"), Settings->FadeTime, 0.15f);
	TestTrue(TEXT("Local player icon is enabled by default"), Settings->bShowForLocalPlayer);
	TestTrue(TEXT("Default widget path is configured"), !Settings->WidgetClass.IsNull());
	return true;
}

#endif
