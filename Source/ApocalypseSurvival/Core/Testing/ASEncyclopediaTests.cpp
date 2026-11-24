#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/WrapBox.h"
#include "Core/Encyclopedia/ASEncyclopediaDiscoverySubsystem.h"
#include "Core/Encyclopedia/ASEncyclopediaMonsterCatalog.h"
#include "Core/Encyclopedia/ASEncyclopediaWidget.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Serialization/MemoryWriter.h"
#include "Slate/SGameLayerManager.h"
#include "Widgets/SWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASEncyclopediaLegacySaveTest, "ApocalypseSurvival.UI.Encyclopedia.LegacySave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASEncyclopediaLegacySaveTest::RunTest(const FString& Parameters)
{
	auto* Save = NewObject<UASEncyclopediaSaveGame>();
	const FSoftObjectPath Monster(TEXT("/Game/ApocalypseSurvival/Data/Enemy/Stats/DA_MonsterStats_Charge.DA_MonsterStats_Charge"));
	Save->EncounteredMonsters.Add(Monster);
	TArray<uint8> Data;
	if (!TestTrue(TEXT("Encode an encounter save"), UGameplayStatics::SaveGameToMemory(Save, Data))) return false;
	TestNull(TEXT("An unrelated header is rejected by the legacy importer"), UASEncyclopediaSaveGame::LoadLegacy(Data));

	auto EncodeClassPath = [](FString Path)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		Writer << Path;
		return Bytes;
	};
	const auto CurrentClass = EncodeClassPath(Save->GetClass()->GetPathName());
	const auto LegacyClass = EncodeClassPath(TEXT("/Script/ApocalypseSurvival.ASCodexSaveGame"));
	for (int32 Offset = 0; Offset <= Data.Num() - CurrentClass.Num(); ++Offset)
	{
		if (FMemory::Memcmp(Data.GetData() + Offset, CurrentClass.GetData(), CurrentClass.Num()) != 0) continue;

		// Substitute the original class name in the save header, keeping the encounter payload intact.
		Data.RemoveAt(Offset, CurrentClass.Num());
		Data.Insert(LegacyClass, Offset);
		const auto* Loaded = UASEncyclopediaSaveGame::LoadLegacy(Data);
		return TestNotNull(TEXT("Saves with the original class name still load"), Loaded)
			&& TestTrue(TEXT("Saved encounters survive the rename"), Loaded->EncounteredMonsters.Contains(Monster));
	}
	AddError(TEXT("Save header did not contain the current class path."));
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASEncyclopediaInteractionTest, "ApocalypseSurvival.UI.Encyclopedia.Interaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASEncyclopediaInteractionTest::RunTest(const FString& Parameters)
{
	const auto* Frontend = GetDefault<UASFrontendSettings>();
	TestEqual(TEXT("Default encyclopedia shortcut is semicolon"), Frontend->GetShortcutDefault(EASMenuShortcut::ToggleEncyclopedia), EKeys::Semicolon);
	const TSubclassOf<UASEncyclopediaWidget> WidgetClass = Frontend->EncyclopediaWidgetClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Screen has a configured Widget Blueprint"),
		Cast<UWidgetBlueprintGeneratedClass>(WidgetClass.Get()))) return false;

	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("EncyclopediaTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	UClass* ControllerClass = LoadClass<AASPlayerController>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PlayerController.BP_PlayerController_C"));
	if (!TestNotNull(TEXT("Gameplay controller Blueprint"), ControllerClass)) return false;
	APlayerController* Player = World->SpawnActor<APlayerController>(ControllerClass);
	if (!TestNotNull(TEXT("Local player"), Local) || !TestNotNull(TEXT("Gameplay controller"), Player)) return false;
	Player->SetPlayer(Local);

	const auto* Settings = Local->GetSubsystem<UASLocalSettingsSubsystem>();
	const auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
	FInputKeyEventArgs Press;
	Press.Key = Settings->GetMenuShortcutKey(EASMenuShortcut::ToggleEncyclopedia);
	Press.Event = IE_Pressed;
	TestTrue(TEXT("Gameplay controller handles the shortcut"), Player->InputKey(Press));
	auto* Screen = Cast<UASEncyclopediaWidget>(UI->GetScreen(UASEncyclopediaWidget::ScreenName));
	if (!TestNotNull(TEXT("Shortcut opened the encyclopedia modal"), Screen)) return false;
	TestTrue(TEXT("UI manager can give keyboard focus to the encyclopedia"), Screen->IsFocusable());
	TestNotNull(TEXT("Dynamic tiles use a Widget Blueprint"),
		Cast<UWidgetBlueprintGeneratedClass>(Screen->EntryWidgetClass.Get()));
	TestNotNull(TEXT("Monster portrait tiles use a Widget Blueprint"),
		Cast<UWidgetBlueprintGeneratedClass>(Screen->MonsterEntryWidgetClass.Get()));

	const auto Click = [Screen](FName Button)
	{
		CastChecked<UButton>(Screen->GetWidgetFromName(Button))->OnClicked.Broadcast();
	};
	auto* Grid = CastChecked<UWrapBox>(Screen->GetWidgetFromName(TEXT("EntryGrid")));
	auto* Details = CastChecked<UScrollBox>(Screen->GetWidgetFromName(TEXT("DetailScroll")));
	auto* DetailName = CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("DetailName")));
	auto* Filter = CastChecked<UComboBoxString>(Screen->GetWidgetFromName(TEXT("CategoryFilter")));
	const int32 ItemCount = Grid->GetChildrenCount();
	TestTrue(TEXT("Item tab uses the game's item definitions"), ItemCount > 0);
	TestTrue(TEXT("Item types are available as filters"), Filter->GetOptionCount() > 4);
	TestEqual(TEXT("Details start collapsed until an item is selected"), Details->GetVisibility(), ESlateVisibility::Collapsed);
	if (auto* Tile = Cast<UUserWidget>(Grid->GetChildAt(1)))
	{
		const auto* TileSize = CastChecked<USizeBox>(Tile->GetWidgetFromName(TEXT("TileSize")));
		const double TileStride = TileSize->GetWidthOverride() + Grid->GetInnerSlotPadding().X;
		TestEqual(TEXT("The authored grid fits four columns"),
			FMath::FloorToInt32((Grid->GetWrapSize() + Grid->GetInnerSlotPadding().X) / TileStride), 4);
		auto* TileButton = CastChecked<UButton>(Tile->GetWidgetFromName(TEXT("EntryButton")));
		TestTrue(TEXT("An encyclopedia tile has no hover tooltip"),
			TileButton->GetToolTipText().IsEmpty() && !TileButton->GetToolTip());
		TileButton->OnClicked.Broadcast();
		TestEqual(TEXT("Clicking a tile opens details"), Details->GetVisibility(), ESlateVisibility::Visible);
		const auto* TileName = CastChecked<UTextBlock>(Tile->GetWidgetFromName(TEXT("EntryName")));
		TestTrue(TEXT("Details belong to the clicked tile"), DetailName->GetText().EqualTo(TileName->GetText()));
	}
	Filter->OnSelectionChanged.Broadcast(Filter->GetOptionAtIndex(1), ESelectInfo::OnMouseClick);
	TestTrue(TEXT("The bag filter leaves a populated subset"), Grid->GetChildrenCount() > 0 && Grid->GetChildrenCount() < ItemCount);
	TArray<FLinearColor> BagRarityColors;
	const auto* DetailStatus = CastChecked<UTextBlock>(Screen->GetWidgetFromName(TEXT("DetailStatus")));
	for (UWidget* Child : Grid->GetAllChildren())
	{
		const auto* Tile = CastChecked<UUserWidget>(Child);
		const auto* TileName = CastChecked<UTextBlock>(Tile->GetWidgetFromName(TEXT("EntryName")));
		const auto* TileStatus = CastChecked<UTextBlock>(Tile->GetWidgetFromName(TEXT("EntryStatus")));
		const FSlateColor Color = TileName->GetColorAndOpacity();
		BagRarityColors.AddUnique(Color.GetSpecifiedColor());
		TestTrue(TEXT("The tile's name and rarity use the same color"), TileStatus->GetColorAndOpacity() == Color);
		CastChecked<UButton>(Tile->GetWidgetFromName(TEXT("EntryButton")))->OnClicked.Broadcast();
		TestTrue(TEXT("Details use the same rarity color as the selected tile"),
			DetailName->GetColorAndOpacity() == Color && DetailStatus->GetColorAndOpacity() == Color);
	}
	TestEqual(TEXT("The four bag rarities have distinct text colors"), BagRarityColors.Num(), 4);

	Click(TEXT("ModulesButton"));
	TestTrue(TEXT("Module tab uses the balance table"), Grid->GetChildrenCount() > 0);
	TestEqual(TEXT("Changing tabs closes details until another tile is clicked"), Details->GetVisibility(), ESlateVisibility::Collapsed);
	Click(TEXT("RelicsButton"));
	TestTrue(TEXT("Relic tab uses the game's relic definitions"), Grid->GetChildrenCount() > 0);
	Click(TEXT("MonstersButton"));
	TestTrue(TEXT("Monster tiers are available as filters"), Filter->GetOptionCount() == 4);
	const auto* Catalog = GetDefault<UASEncyclopediaSettings>()->MonsterCatalog.LoadSynchronous();
	const TSoftObjectPtr<UASMonsterDefinition> EggDefinition(FSoftObjectPath(
		TEXT("/Game/ApocalypseSurvival/Data/Enemy/Definitions/DA_SpiderEliteEgg.DA_SpiderEliteEgg")));
	if (TestNotNull(TEXT("The monster catalog is configured"), Catalog))
	{
		TestNotNull(TEXT("The boss egg uses a portrait from the separate catalog"),
			Catalog->ActorPortraits.FindRef(EggDefinition).LoadSynchronous());
	}

	auto* Config = LoadObject<UMassEntityConfigAsset>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Data/Enemy/MassEntityConfigs/DA_MassMonster_Charge.DA_MassMonster_Charge"));
	auto* Mass = World->GetSubsystem<UASMassMonsterSubsystem>();
	auto* Query = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
	if (TestNotNull(TEXT("Mass charge monster config"), Config)
		&& TestNotNull(TEXT("Mass spawner"), Mass) && TestNotNull(TEXT("Mass encounter query"), Query))
	{
		const FTransform Near(FVector(100.0, 0.0, 0.0));
		TArray<FMassEntityHandle> Monsters;
		const auto Spawn = Mass->SpawnMonsters(*Config, MakeArrayView(&Near, 1), EASMassMonsterWorldBehavior::DayTerritory, Monsters);
		if (TestTrue(TEXT("Spawn actual Mass monster"), Spawn.IsSuccess()) && Monsters.Num() == 1)
		{
			auto& Manager = World->GetSubsystem<UMassEntitySubsystem>()->GetMutableEntityManager();
			auto& Fog = Manager.GetFragmentDataChecked<FASMassMonsterFogVisibilityFragment>(Monsters[0]);
			Fog.bInitialized = true;
			Fog.bVisibleToLocalTeam = false;
			const UASMonsterStatDefinition* Encounter = nullptr;
			auto Discover = [&Encounter](const UDataAsset& Asset) { Encounter = Cast<UASMonsterStatDefinition>(&Asset); };
			Query->ForEachVisibleMonsterTypeInRange(FVector::ZeroVector, 2000.0f, Discover);
			TestNull(TEXT("Fog-hidden monsters cannot register an encounter"), Encounter);
			Fog.bVisibleToLocalTeam = true;
			Query->ForEachVisibleMonsterTypeInRange(FVector(2500.0, 0.0, 0.0), 2000.0f, Discover);
			TestNull(TEXT("Out-of-range monsters cannot register an encounter"), Encounter);
			Query->ForEachVisibleMonsterTypeInRange(FVector::ZeroVector, 2000.0f, Discover);
			if (TestNotNull(TEXT("A nearby visible Mass monster exposes its stat asset to the encyclopedia"), Encounter))
			{
				const auto* Presentation = Catalog ? Catalog->FindPresentation(FSoftObjectPath(Encounter)) : nullptr;
				if (TestNotNull(TEXT("The stat asset resolves to a separate encyclopedia entry"), Presentation))
				{
					TestFalse(TEXT("Its authored name is available"), Presentation->DisplayName.IsEmpty());
					TestFalse(TEXT("Its authored description is available"), Presentation->Description.IsEmpty());
					TestNotNull(TEXT("Its authored portrait is available"), Presentation->Icon.LoadSynchronous());
				}
			}
			Mass->DestroyMonster(Monsters[0]);
		}
	}

	Click(TEXT("CloseButton"));
	TestNull(TEXT("Close releases the modal"), UI->GetScreen(UASEncyclopediaWidget::ScreenName));
	Player->InputKey(Press);
	if (auto* Reopened = UI->GetScreen(UASEncyclopediaWidget::ScreenName))
	{
		const FKeyEvent ClosePress(Press.Key, FModifierKeysState(), 0, false, 0, 0);
		TestTrue(TEXT("The focused encyclopedia consumes its close shortcut"),
			Reopened->TakeWidget()->OnPreviewKeyDown(FGeometry(), ClosePress).IsEventHandled());
	}
	TestNull(TEXT("The shortcut also closes the encyclopedia from UI-only input"), UI->GetScreen(UASEncyclopediaWidget::ScreenName));

	auto* FreshModel = NewObject<UASEncyclopediaViewModel>();
	FreshModel->Initialize(nullptr);
	FreshModel->SelectTab(EASEncyclopediaTab::Modules);
	const auto* Locked = FreshModel->VisibleEntries.FindByPredicate([](const FASEncyclopediaEntry& Entry) { return Entry.bLocked; });
	if (TestNotNull(TEXT("A fresh profile has story-locked modules"), Locked))
	{
		FreshModel->SelectEntry(Locked->Id);
		TestTrue(TEXT("A locked module can still be selected"), FreshModel->SelectedEntry.Id == Locked->Id);
		TestFalse(TEXT("Selecting a locked module supplies its unlock requirement"), FreshModel->SelectedEntry.UnlockCondition.IsEmpty());
	}
	FreshModel->SelectTab(EASEncyclopediaTab::Monsters);
	TestTrue(TEXT("A profile with no encounters has an empty monster tab"), FreshModel->VisibleEntries.IsEmpty());
	return true;
}

#endif
