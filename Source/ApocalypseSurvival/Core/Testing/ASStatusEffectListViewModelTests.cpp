#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "Core/Combat/ASElementTags.h"
#include "Core/UI/ViewModels/ASStatusEffectListViewModel.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASStatusEffectListViewModelTest,
	"ApocalypseSurvival.UI.StatusEffects.ActiveEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASStatusEffectListViewModelTest::RunTest(const FString&)
{
	const FGameplayTag Burn = ASGameplayTags::Debuff_Element_Burn;
	const FGameplayTag Marked = ASGameplayTags::Debuff_Element_Marked;
	const FGameplayTag Element = Burn.RequestDirectParent();
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FASStatusEffectIconRow::StaticStruct();

	FASStatusEffectIconRow Row;
	Row.Category = EASStatusEffectCategory::Debuff;
	Row.Icon = TSoftObjectPtr<UTexture2D>(FSoftObjectPath(
		TEXT("/Game/Resources/Characters/StatusIcons/T_Status_Burn.T_Status_Burn")));
	Row.EffectTag = Element;
	Table->AddRow(TEXT("Element"), Row);
	Row.EffectTag = Marked;
	Row.SortOrder = 10;
	Table->AddRow(TEXT("Marked"), Row);
	Row.EffectTag = Burn;
	Row.SortOrder = 20;
	Table->AddRow(TEXT("Burn"), Row);

	UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>();
	UASStatusEffectListViewModel* Model = NewObject<UASStatusEffectListViewModel>();
	ASC->AddLooseGameplayTag(Burn);
	Model->Bind(ASC, Table);
	TestEqual(TEXT("Binding includes the existing burn but excludes its implicit parent"), Model->GetActiveEffects().Num(), 1);

	ASC->AddLooseGameplayTag(Marked);
	const TArray<FASActiveStatusEffect>& Effects = Model->GetActiveEffects();
	if (TestEqual(TEXT("Different effects can appear together"), Effects.Num(), 2))
	{
		TestTrue(TEXT("Icons follow the authored sort order"),
			Effects[0].Definition.EffectTag == Marked && Effects[1].Definition.EffectTag == Burn);
	}
	ASC->AddLooseGameplayTag(Element);
	TestEqual(TEXT("An explicitly applied parent can appear while a child is active"), Effects.Num(), 3);
	ASC->RemoveLooseGameplayTag(Element);
	TestEqual(TEXT("The parent icon clears while the child remains"), Effects.Num(), 2);

	ASC->AddLooseGameplayTag(Burn);
	ASC->RemoveLooseGameplayTag(Burn);
	TestEqual(TEXT("One icon remains for every still-active registered tag"), Effects.Num(), 2);
	ASC->RemoveLooseGameplayTag(Burn);
	TestEqual(TEXT("The icon clears after the last instance is removed"), Effects.Num(), 1);

	Model->Unbind();
	ASC->AddLooseGameplayTag(Burn);
	TestTrue(TEXT("The unbound model clears its list and stops listening"), Effects.IsEmpty());

	Model->Bind(nullptr, Table);
	const FASStatusEffectStack ReplicatedStacks[] = {{Burn, 3}, {Marked, 1}};
	Model->SetReplicatedStacks(ReplicatedStacks);
	if (TestEqual(TEXT("The remote model displays both replicated effects without an ASC"), Effects.Num(), 2))
	{
		TestEqual(TEXT("A remote icon uses the server's actual stack count"), Effects[1].StackCount, 3);
	}
	const FASStatusEffectStack ReducedStacks[] = {{Burn, 1}};
	Model->SetReplicatedStacks(ReducedStacks);
	if (TestEqual(TEXT("An effect absent from a newer snapshot disappears"), Effects.Num(), 1))
	{
		TestEqual(TEXT("The remaining icon uses the new stack count"), Effects[0].StackCount, 1);
	}
	return true;
}

#endif
