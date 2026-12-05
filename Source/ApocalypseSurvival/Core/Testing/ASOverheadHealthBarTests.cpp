#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Characters/Player/ASOverheadHealthBarComponent.h"
#include "Characters/Player/ASOverheadHealthBarSettings.h"
#include "Characters/Player/UI/ViewModels/ASOverheadHealthBarViewModel.h"
#include "Core/Combat/ASElementTags.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOverheadHealthBarViewModelTest,
	"ApocalypseSurvival.OverheadHealthBar.ViewModelMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOverheadHealthBarViewModelTest::RunTest(const FString& Parameters)
{
	UASOverheadHealthBarViewModel* ViewModel = NewObject<UASOverheadHealthBarViewModel>();
	if (!TestNotNull(TEXT("ViewModel"), ViewModel)) return false;
	ViewModel->SetHealthAnimationDuration(0.25f);
	ViewModel->SetHealth(50.f, 100.f);
	TestEqual(TEXT("Health maps to half"), ViewModel->GetHealthPercent(), 0.5f);
	TestEqual(TEXT("Displayed health starts before its animation"), ViewModel->GetDisplayHealthPercent(), 0.f);
	ViewModel->AdvanceHealthAnimation(0.125f);
	TestTrue(TEXT("Displayed health interpolates"), FMath::IsNearlyEqual(ViewModel->GetDisplayHealthPercent(), 0.25f));
	ViewModel->AdvanceHealthAnimation(0.125f);
	TestEqual(TEXT("Displayed health reaches its target"), ViewModel->GetDisplayHealthPercent(), 0.5f);
	ViewModel->SetHealth(10.f, 0.f);
	TestEqual(TEXT("Zero max health maps to zero"), ViewModel->GetHealthPercent(), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASOverheadHealthBarResolveColorTest,
	"ApocalypseSurvival.OverheadHealthBar.ResolveFillColor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASOverheadHealthBarResolveColorTest::RunTest(const FString& Parameters)
{
	const FGameplayTag BurnTag = ASGameplayTags::Debuff_Element_Burn;
	const FGameplayTag OtherTag = ASGameplayTags::Debuff_Element_Frozen;
	const FLinearColor Base = FLinearColor::Green;
	const FLinearColor Burn = FLinearColor::Red;
	const FLinearColor Other = FLinearColor::Blue;
	FASOverheadHealthStatusColor Rows[3];
	Rows[0].StatusTag = BurnTag;
	Rows[0].Color = Burn;
	Rows[0].Priority = 10;
	Rows[1].StatusTag = OtherTag;
	Rows[1].Color = Other;
	Rows[1].Priority = 20;
	Rows[2].StatusTag = BurnTag;
	Rows[2].Color = FLinearColor::Yellow;
	Rows[2].Priority = 10;

	FGameplayTagContainer OwnedTags;
	TestEqual(TEXT("No statuses use the base color"), UASOverheadHealthBarComponent::ResolveFillColor(Rows, OwnedTags, Base), Base);
	OwnedTags.AddTag(BurnTag);
	TestEqual(TEXT("One status uses its color"), UASOverheadHealthBarComponent::ResolveFillColor(Rows, OwnedTags, Base), Burn);
	OwnedTags.AddTag(OtherTag);
	TestEqual(TEXT("Highest priority status wins"), UASOverheadHealthBarComponent::ResolveFillColor(Rows, OwnedTags, Base), Other);
	Rows[1].Priority = 10;
	TestEqual(TEXT("Tied priorities keep the first configured match"), UASOverheadHealthBarComponent::ResolveFillColor(Rows, OwnedTags, Base), Burn);
	return true;
}

#endif
