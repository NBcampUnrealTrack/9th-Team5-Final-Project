#if WITH_DEV_AUTOMATION_TESTS

#include "Components/Border.h"
#include "Components/Button.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/Crafting/ASCraftingCatalog.h"
#include "Items/Crafting/ASCraftingComponent.h"
#include "Items/Crafting/ASCraftingRecipeDefinition.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/UI/ASCraftingEntryWidget.h"
#include "Items/UI/ViewModels/ASCraftingEntryViewModel.h"
#include "Items/UI/ViewModels/ASCraftingViewModel.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCraftingMaterialNavigationTest,
	"ApocalypseSurvival.UI.Crafting.MaterialNavigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCraftingMaterialNavigationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	APlayerController* Controller = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Test player controller"), Controller)) return false;
	auto* Crafting = NewObject<UASCraftingComponent>(Controller);
	Crafting->RegisterComponent();
	Crafting->Catalog = NewObject<UASCraftingCatalog>(Crafting);

	auto* Output = NewObject<UASItemDefinition>(Crafting);
	Output->ItemType = EASItemType::Ammo;
	auto* Intermediate = NewObject<UASItemDefinition>(Crafting);
	Intermediate->ItemType = EASItemType::CraftingMaterial;
	Intermediate->DisplayName = FText::FromString(TEXT("Craftable material"));
	auto* Raw = NewObject<UASItemDefinition>(Crafting);
	Raw->ItemType = EASItemType::CraftingMaterial;
	auto* AmmoRecipe = NewObject<UASCraftingRecipeDefinition>(Crafting->Catalog);
	AmmoRecipe->RecipeId = TEXT("Test.Ammo");
	AmmoRecipe->DisplayName = FText::FromString(TEXT("Test Ammo"));
	AmmoRecipe->Result = { Output, 1 };
	AmmoRecipe->Ingredients = {{ Intermediate, 2 }, { Raw, 1 }};
	auto* MaterialRecipe = NewObject<UASCraftingRecipeDefinition>(Crafting->Catalog);
	MaterialRecipe->RecipeId = TEXT("Test.Intermediate");
	MaterialRecipe->Result = { Intermediate, 1 };
	MaterialRecipe->Ingredients = {{ Raw, 1 }};
	const auto AddRangedRecipe = [Crafting, Raw](FName Id, EASLootRarity Rarity)
	{
		auto* Weapon = NewObject<UASItemDefinition>(Crafting);
		Weapon->WeaponType = EASWeaponType::Ranged;
		Weapon->Rarity = Rarity;
		auto* Recipe = NewObject<UASCraftingRecipeDefinition>(Crafting->Catalog);
		Recipe->RecipeId = Id;
		Recipe->Result = { Weapon, 1 };
		Recipe->Ingredients = {{ Raw, 1 }};
		return Recipe;
	};
	auto* EpicRecipe = AddRangedRecipe(TEXT("Test.EpicRanged"), EASLootRarity::Epic);
	auto* LegendaryRecipe = AddRangedRecipe(TEXT("Test.LegendaryRanged"), EASLootRarity::Legendary);
	Crafting->Catalog->Recipes = { AmmoRecipe, MaterialRecipe, EpicRecipe, LegendaryRecipe };

	auto* Model = NewObject<UASCraftingViewModel>();
	Model->Initialize(Controller);
	ON_SCOPE_EXIT { Model->Shutdown(); };
	if (!TestEqual(TEXT("All four recipes are listed"), Model->RecipeEntries.Num(), 4)) return false;
	TestEqual(TEXT("The Legendary ranged recipe is first"), Model->RecipeEntries[0]->GetRecipeId(), LegendaryRecipe->RecipeId);
	TestEqual(TEXT("The Epic ranged recipe follows it"), Model->RecipeEntries[1]->GetRecipeId(), EpicRecipe->RecipeId);

	const auto RecipeRowClass = LoadClass<UASCraftingEntryWidget>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_CraftingRecipeEntry.WBP_CraftingRecipeEntry_C"));
	if (!TestNotNull(TEXT("The recipe row Blueprint loads"), RecipeRowClass)) return false;
	auto* FirstRecipeRow = CreateWidget<UASCraftingEntryWidget>(World, RecipeRowClass);
	if (!TestNotNull(TEXT("The first recipe row can be created"), FirstRecipeRow)) return false;
	const auto* Frame = Cast<UBorder>(FirstRecipeRow->GetWidgetFromName(TEXT("SelectionFrame")));
	if (!TestNotNull(TEXT("The recipe row has its Designer frame"), Frame)) return false;
	const FLinearColor DefaultColor = Frame->GetBrushColor();
	FirstRecipeRow->SetViewModel(Model->RecipeEntries[0]);
	const TSharedRef<SWidget> SlateRecipeRow = FirstRecipeRow->TakeWidget();
	TestTrue(TEXT("The first recipe shows its selection color"), Frame->GetBrushColor() != DefaultColor);
	Model->SelectRecipe(EpicRecipe->RecipeId);
	TestEqual(TEXT("Selecting a second recipe restores the first row's Designer color"), Frame->GetBrushColor(), DefaultColor);

	const FString AmmoCategory = Model->GetRecipeCategories().Last();
	Model->SetRecipeFilter(FText::FromString(TEXT("Ammo")), AmmoCategory);
	TestEqual(TEXT("The filter hides the material recipe"), Model->RecipeEntries.Num(), 1);
	TestEqual(TEXT("The ammo recipe is selected"), Model->SelectedRecipe, AmmoRecipe->RecipeId);
	if (!TestEqual(TEXT("The recipe has two material rows"), Model->MaterialEntries.Num(), 2)) return false;
	TestTrue(TEXT("A craftable ingredient is clickable without enough items to craft it"), Model->MaterialEntries[0]->Presentation.bEnabled);
	TestFalse(TEXT("A raw ingredient without a recipe is disabled"), Model->MaterialEntries[1]->Presentation.bEnabled);
	Model->MaterialEntries[1]->Select();
	TestEqual(TEXT("Selecting an ingredient without a recipe leaves the selection"), Model->SelectedRecipe, AmmoRecipe->RecipeId);

	const auto MaterialRowClass = LoadClass<UASCraftingEntryWidget>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Items/UI/WBP_CraftingMaterialEntry.WBP_CraftingMaterialEntry_C"));
	if (!TestNotNull(TEXT("The material row Blueprint loads"), MaterialRowClass)) return false;
	auto* Row = CreateWidget<UASCraftingEntryWidget>(World, MaterialRowClass);
	if (!TestNotNull(TEXT("The material row can be created"), Row)) return false;
	Row->SetViewModel(Model->MaterialEntries[0]);
	const TSharedRef<SWidget> SlateRow = Row->TakeWidget();
	auto* SelectButton = Cast<UButton>(Row->GetWidgetFromName(TEXT("SelectButton")));
	if (!TestNotNull(TEXT("The material row has a Designer button"), SelectButton)) return false;
	TestTrue(TEXT("The Designer button is enabled for this ingredient"), SelectButton->GetIsEnabled());
	TestTrue(TEXT("The material button has no hover tooltip"), SelectButton->GetToolTipText().IsEmpty());
	SelectButton->OnClicked.Broadcast();

	TestEqual(TEXT("The material button opens its own recipe"), Model->SelectedRecipe, MaterialRecipe->RecipeId);
	TestTrue(TEXT("An obstructing search is cleared"), Model->RecipeSearchText.IsEmpty());
	TestEqual(TEXT("An obstructing category resets to All"), Model->RecipeCategoryFilter, Model->GetRecipeCategories()[0]);
	TestEqual(TEXT("The destination is visible in the full recipe list"), Model->RecipeEntries.Num(), 4);
	if (TestEqual(TEXT("The destination shows its own material list"), Model->MaterialEntries.Num(), 1))
		TestEqual(TEXT("The destination shows the raw material it needs"), Model->MaterialEntries[0]->GetDefinition(), Raw);
	return true;
}

#endif
