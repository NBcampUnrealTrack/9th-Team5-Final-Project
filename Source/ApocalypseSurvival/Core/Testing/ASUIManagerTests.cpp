#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Cheats/ASDeveloperAccess.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Settings/ASLocalSettingsSaveGame.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/NamedSlot.h"
#include "Components/VerticalBox.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ASInGameMenuWidget.h"
#include "Core/UI/ASDeveloperMenuWidget.h"
#include "Core/UI/ASJoinRoomWidget.h"
#include "Core/UI/ASLeaveRoomConfirmationWidget.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Core/UI/ASLobbyWidget.h"
#include "Core/UI/ASMatchmakingBrowserWidget.h"
#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Core/UI/ViewModels/ASJoinRoomViewModel.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASDroppedItem.h"
#include "Items/Loot/ASLootSettings.h"
#include "Slate/SGameLayerManager.h"
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASUIManagerLifecycleTest,
	"ApocalypseSurvival.UI.Manager.ModalLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASUIManagerLifecycleTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("UIManagerTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	TSharedRef<SGameLayerManager> Layers = SNew(SGameLayerManager);
	Viewport->SetGameLayerManager(Layers);
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	APlayerController* Player = World->SpawnActor<APlayerController>();
	if (TestNotNull(TEXT("Local player"), Local) && TestNotNull(TEXT("Controller"), Player))
	{
		Player->SetPlayer(Local);
		Player->bShowMouseCursor = false;
		UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
		if (TestNotNull(TEXT("Local UI manager"), UI))
		{
			UUserWidget* HUD = UI->OpenHUD(TEXT("GameHUD"), UASInGameMenuWidget::StaticClass());
			TestNotNull(TEXT("HUD opens"), HUD);
			TestFalse(TEXT("Opening HUD does not show cursor"), Player->bShowMouseCursor);
			TestEqual(TEXT("Repeated HUD open reuses the instance"), UI->OpenHUD(TEXT("GameHUD"), UASInGameMenuWidget::StaticClass()), HUD);
			if (HUD) TestEqual(TEXT("HUD container does not intercept pointer input"), HUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
			UUserWidget* Menu = UI->OpenScreen(TEXT("Menu"), UASInGameMenuWidget::StaticClass(), 20);
			if (TestNotNull(TEXT("Menu opens"), Menu))
			{
				TestEqual(TEXT("Repeated open reuses the same screen"),
					UI->OpenScreen(TEXT("Menu"), UASInGameMenuWidget::StaticClass(), 20), Menu);
				TestTrue(TEXT("Menu is owned by this player"), Menu->GetOwningLocalPlayer() == Local);
				TestTrue(TEXT("Opening menu shows cursor"), Player->bShowMouseCursor);
				const auto PopupClass = UASLeaveRoomConfirmationWidget::GetConfiguredClass();
				TestTrue(TEXT("Leave confirmation uses a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(PopupClass.Get()) != nullptr);
				UUserWidget* Popup = UI->OpenScreen(TEXT("Popup"), PopupClass, 200);
				if (TestNotNull(TEXT("Popup opens"), Popup))
				{
					Popup->RemoveFromParent();
					TestNull(TEXT("Self-closed popup is no longer open"), UI->GetScreen(TEXT("Popup")));
					TestEqual(TEXT("Underlying menu stays open"), UI->GetScreen(TEXT("Menu")), Menu);
					UI->OpenScreen(TEXT("Popup"), PopupClass, 200);
				}
				UI->CloseScreen(TEXT("Menu"));
				TestEqual(TEXT("Closing menu leaves HUD displayed"), UI->GetHUD(TEXT("GameHUD")), HUD);
				TestNull(TEXT("Closing root closes menu"), UI->GetScreen(TEXT("Menu")));
				TestNull(TEXT("Closing root closes its popups"), UI->GetScreen(TEXT("Popup")));
				TestFalse(TEXT("Last close restores cursor state"), Player->bShowMouseCursor);
				UI->OpenScreen(TEXT("Menu"), UASInGameMenuWidget::StaticClass());
				UI->CloseAllScreens(false);
				TestTrue(TEXT("Travel/result cleanup leaves input owner untouched"), Player->bShowMouseCursor);
				UI->OpenScreen(TEXT("Menu"), UASInGameMenuWidget::StaticClass());
				UI->PlayerControllerChanged(nullptr);
				TestNull(TEXT("Controller change clears HUD"), UI->GetHUD(TEXT("GameHUD")));
				HUD = UI->OpenHUD(TEXT("GameHUD"), UASInGameMenuWidget::StaticClass());
				TestNull(TEXT("Controller change clears old UI"), UI->GetScreen(TEXT("Menu")));
				UUserWidget* MainMenu = UASUIManagerSubsystem::OpenScreenForPlayer(Player, TEXT("MainMenu"), UASInGameMenuWidget::StaticClass());
				TestNotNull(TEXT("HUD entry point opens a local managed menu"), MainMenu);
				UI->CloseScreen(TEXT("MainMenu"), false);
				UUserWidget* ExistingLobby = CreateWidget<UUserWidget>(Player, UASInGameMenuWidget::StaticClass());
				ExistingLobby->AddToPlayerScreen();
				TestEqual(TEXT("Legacy lobby is adopted without recreation"), UI->ShowScreen(TEXT("Lobby"), ExistingLobby), ExistingLobby);
				TestEqual(TEXT("Managed lobby is the existing instance"), UI->GetScreen(TEXT("Lobby")), ExistingLobby);
				UI->CloseScreen(TEXT("Lobby"), false);
				TestFalse(TEXT("Transition removes the managed lobby"), ExistingLobby->IsInViewport());
				UI->OpenScreen(TEXT("Menu"), UASInGameMenuWidget::StaticClass());
				UUserWidget* Result = CreateWidget<UUserWidget>(Player, UASInGameMenuWidget::StaticClass());
				UASUIManagerSubsystem::ShowResultScreen(Result);
				TestEqual(TEXT("Result transition preserves the underlying HUD"), UI->GetHUD(TEXT("GameHUD")), HUD);
				TestNull(TEXT("Result replaces the open menu"), UI->GetScreen(TEXT("Menu")));
				TestEqual(TEXT("Result is managed"), UI->GetScreen(TEXT("GameResult")), Result);
				Player->bShowMouseCursor = false;
				UI->CloseAllScreens();
				TestFalse(TEXT("Closing result does not restore gameplay or override external cursor changes"), Player->bShowMouseCursor);
				UI->CloseHUD(TEXT("GameHUD"));
				TestNull(TEXT("HUD closes independently"), UI->GetHUD(TEXT("GameHUD")));
				TestFalse(TEXT("Closing HUD does not change cursor"), Player->bShowMouseCursor);
				HUD = UI->OpenHUD(TEXT("GameHUD"), UASInGameMenuWidget::StaticClass());
				if (HUD) HUD->RemoveFromParent();
				TestNull(TEXT("Self-removed HUD is unregistered"), UI->GetHUD(TEXT("GameHUD")));
				UUserWidget* ExistingHUD = CreateWidget<UUserWidget>(Player, UASInGameMenuWidget::StaticClass());
				ExistingHUD->AddToPlayerScreen();
				UASUIManagerSubsystem::ShowHUDForWidget(ExistingHUD, TEXT("GameHUD"));
				TestEqual(TEXT("Existing HUD can be adopted through the Blueprint entry point"), UI->GetHUD(TEXT("GameHUD")), ExistingHUD);
				UI->CloseAllHUDs();
				TestFalse(TEXT("HUD cleanup removes adopted HUD"), ExistingHUD->IsInViewport());
				TestFalse(TEXT("HUD cleanup leaves cursor unchanged"), Player->bShowMouseCursor);
			}
		}
	}
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDeveloperModePolicyTest,
	"ApocalypseSurvival.UI.DeveloperMode.Policy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDeveloperModePolicyTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Shipping's DeveloperMode argument enables the UI"),
		ASDeveloperAccess::HasDeveloperModeArgument(TEXT("-log -DeveloperMode")));
	TestFalse(TEXT("Shipping's developer UI defaults to disabled without the argument"),
		ASDeveloperAccess::HasDeveloperModeArgument(TEXT("-log")));
	TestFalse(TEXT("A different argument with a similar name does not opt in"),
		ASDeveloperAccess::HasDeveloperModeArgument(TEXT("-DeveloperModePreview")));

#if !UE_BUILD_SHIPPING
	UASLocalSettingsSubsystem* Settings = NewObject<UASLocalSettingsSubsystem>(NewObject<ULocalPlayer>(GEngine));
	TestTrue(TEXT("Developer UI is enabled before a save has been loaded"), Settings->IsDeveloperModeEnabled());
	Settings->Settings = NewObject<UASLocalSettingsSaveGame>(Settings);
	Settings->Settings->bDeveloperModeEnabled = false;
	TestTrue(TEXT("A disabled developer mode in a legacy save does not hide the UI"), Settings->IsDeveloperModeEnabled());
	Settings->Settings->bDeveloperModeEnabled = true;
	TestTrue(TEXT("An enabled developer mode in a legacy save keeps the UI visible"), Settings->IsDeveloperModeEnabled());
#endif
	return true;
}

#if !UE_BUILD_SHIPPING
namespace
{
	UButton* FindDeveloperItemButton(const UScrollBox& List, const FText& DisplayName)
	{
		for (UWidget* Child : List.GetAllChildren())
		{
			const UASDeveloperItemEntryWidget* Entry = Cast<UASDeveloperItemEntryWidget>(Child);
			const UTextBlock* Label = Entry ? Cast<UTextBlock>(Entry->GetWidgetFromName(TEXT("ItemNameText"))) : nullptr;
			if (Label && Label->GetText().EqualTo(DisplayName)) return Cast<UButton>(Entry->GetWidgetFromName(TEXT("ItemButton")));
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDeveloperModeMenuTest,
	"ApocalypseSurvival.UI.DeveloperMode.SettingsAndItemGrants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDeveloperModeMenuTest::RunTest(const FString& Parameters)
{
	UClass* ControllerClass = LoadClass<AASPlayerController>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PlayerController.BP_PlayerController_C"));
	if (!TestNotNull(TEXT("Gameplay controller class"), ControllerClass)) return false;

	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(TEXT("DeveloperModeTest"));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	AASPlayerController* Player = World->SpawnActor<AASPlayerController>(ControllerClass);
	if (TestNotNull(TEXT("Local player"), Local) && TestNotNull(TEXT("Gameplay controller"), Player))
	{
		Player->SetPlayer(Local);
		UASInGameMenuWidget* Menu = CreateWidget<UASInGameMenuWidget>(Player, UASInGameMenuWidget::StaticClass());
		const TSharedRef<SWidget> MenuSlate = Menu->TakeWidget();
		UWidgetSwitcher* Pages = CastChecked<UWidgetSwitcher>(Menu->GetWidgetFromName(TEXT("MenuScreenSwitcher")));
		UASSettingsWidget* Panel = Cast<UASSettingsWidget>(Pages->GetActiveWidget());
		if (!TestNotNull(TEXT("ESC opens directly to gameplay settings"), Panel)) return false;
		TestNull(TEXT("The settings panel has no developer checkbox"), Panel->GetWidgetFromName(TEXT("DeveloperModeCheckBox")));

		UButton* DeveloperButton = Cast<UButton>(Panel->GetWidgetFromName(TEXT("DeveloperMenuButton")));
		if (!TestNotNull(TEXT("The settings panel has a developer menu action"), DeveloperButton)) return false;
		TestEqual(TEXT("Development builds show the developer action"), DeveloperButton->GetVisibility(), ESlateVisibility::Visible);
		Player->EnableCheats();
		UASCheatManager* Cheats = Cast<UASCheatManager>(Player->CheatManager);
		DeveloperButton->OnClicked.Broadcast();
		UASDeveloperMenuWidget* DeveloperMenu = Cast<UASDeveloperMenuWidget>(Pages->GetActiveWidget());
		if (TestNotNull(TEXT("The settings action opens the configured developer menu blueprint"), DeveloperMenu)
			&& TestNotNull(TEXT("Gameplay controller creates its cheat manager"), Cheats))
		{
			CastChecked<UButton>(DeveloperMenu->GetWidgetFromName(TEXT("BackButton")))->OnClicked.Broadcast();
			TestTrue(TEXT("Back returns to the same settings page"), Pages->GetActiveWidget() == Panel);
			DeveloperButton->OnClicked.Broadcast();
			TestTrue(TEXT("The developer menu opens again"), Pages->GetActiveWidget() == DeveloperMenu);

			UClass* CharacterClass = LoadClass<AASPlayerCharacter>(nullptr, TEXT(
				"/Game/ApocalypseSurvival/Characters/Player/BluePrints/BP_PlayerCharacter_Jaei.BP_PlayerCharacter_Jaei_C"));
			if (TestNotNull(TEXT("Player character class"), CharacterClass))
			{
				AASPlayerState* State = World->SpawnActor<AASPlayerState>();
				AASPlayerCharacter* Character = World->SpawnActor<AASPlayerCharacter>(CharacterClass);
				Player->SetPlayerState(State);
				Player->Possess(Character);
				DeveloperMenu->TakeWidget()->Tick(FGeometry(), 0.0, 0.0f);
				UButton* GodButton = Cast<UButton>(DeveloperMenu->GetWidgetFromName(TEXT("GodButton")));
				const UTextBlock* GodLabel = Cast<UTextBlock>(DeveloperMenu->GetWidgetFromName(TEXT("GodStatusText")));
				if (TestNotNull(TEXT("DebugGod button is authored"), GodButton)
					&& TestNotNull(TEXT("DebugGod status text is authored"), GodLabel))
				{
					TestEqual(TEXT("God label starts OFF"), GodLabel->GetText().ToString(), FString(TEXT("OFF")));
					GodButton->OnClicked.Broadcast();
					TestEqual(TEXT("God label updates to ON"), GodLabel->GetText().ToString(), FString(TEXT("ON")));
					GodButton->OnClicked.Broadcast();
					TestEqual(TEXT("God label updates back to OFF"), GodLabel->GetText().ToString(), FString(TEXT("OFF")));
				}
			}

			const TArray<FASCheatItem> Weapons = UASCheatManager::GetGrantableItems(true);
			const TArray<FASCheatItem> Items = UASCheatManager::GetGrantableItems(false);
			const auto IsAxe = [](const FASCheatItem& Item) { return Item.Name == TEXT("Axe"); };
			const auto IsBag = [](const FASCheatItem& Item) { return Item.Name == TEXT("Bag01"); };
			TestTrue(TEXT("Axe appears only in the weapon picker"), Weapons.ContainsByPredicate(IsAxe) && !Items.ContainsByPredicate(IsAxe));
			TestTrue(TEXT("Bag appears only in the item picker"), Items.ContainsByPredicate(IsBag) && !Weapons.ContainsByPredicate(IsBag));

			UASInventoryComponent* Inventory = Player->GetInventoryComponent();
			const UASItemDefinition* Axe = LoadObject<UASItemDefinition>(nullptr,
				TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Axe.PDA_Item_Axe"));
			const UASItemDefinition* Bag = LoadObject<UASItemDefinition>(nullptr,
				TEXT("/Game/ApocalypseSurvival/Items/Definitions/PDA_Item_Bag01.PDA_Item_Bag01"));
			if (TestNotNull(TEXT("Axe definition"), Axe) && TestNotNull(TEXT("Bag definition"), Bag))
			{
				Cheats->DebugGiveItem(TEXT("Axe"), 4);
				TestEqual(TEXT("Item command rejects weapon names"), Inventory->GetItemCount(Axe), 0);
				auto Click = [DeveloperMenu](FName Name)
				{
					CastChecked<UButton>(DeveloperMenu->GetWidgetFromName(Name))->OnClicked.Broadcast();
				};
				const UScrollBox* List = CastChecked<UScrollBox>(DeveloperMenu->GetWidgetFromName(TEXT("ItemList")));
				Click(TEXT("GiveWeaponButton"));
				UButton* AxeButton = FindDeveloperItemButton(*List, Axe->DisplayName);
				if (TestNotNull(TEXT("Axe appears as a weapon row blueprint"), AxeButton)) AxeButton->OnClicked.Broadcast();
				TestEqual(TEXT("Weapon command grants one"), Inventory->GetItemCount(Axe), 1);
				Click(TEXT("BackButton"));
				Click(TEXT("GiveItemButton"));
				UButton* BagButton = FindDeveloperItemButton(*List, Bag->DisplayName);
				if (TestNotNull(TEXT("Bag appears as a non-weapon row blueprint"), BagButton))
				{
					BagButton->OnClicked.Broadcast();
					auto* Input = CastChecked<UEditableTextBox>(DeveloperMenu->GetWidgetFromName(TEXT("AmountInput")));
					Input->SetText(FText::FromString(TEXT("2")));
					Click(TEXT("ConfirmAmountButton"));
				}
				TestEqual(TEXT("Item command grants the requested quantity"), Inventory->GetItemCount(Bag), 2);
			}
		}
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASDroppedItemNameTest, "ApocalypseSurvival.UI.DroppedItemName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASDroppedItemNameTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("DroppedItemNameTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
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
	if (!TestNotNull(TEXT("Local player"), Local) || !TestNotNull(TEXT("Controller class"), ControllerClass)) return false;
	auto* Player = World->SpawnActor<AASPlayerController>(ControllerClass);
	if (!TestNotNull(TEXT("Local player controller"), Player)) return false;
	Player->SetPlayer(Local);
	if (!TestNotNull(TEXT("Player input"), Player->PlayerInput.Get())) return false;
	auto* Interaction = Player->GetItemInteractionComponent();
	TestFalse(TEXT("Always-show starts disabled"), Interaction->AreDroppedItemNamesVisible());

	AASDroppedItem* Drop = World->SpawnActor<AASDroppedItem>();
	if (!TestNotNull(TEXT("Spawned dropped item"), Drop)) return false;
	Drop->DispatchBeginPlay();
	auto* Component = Drop->FindComponentByClass<UASDroppedItemNameComponent>();
	auto* Label = Component ? Cast<UASDroppedItemNameWidget>(Component->GetUserWidgetObject()) : nullptr;
	if (!TestNotNull(TEXT("The drop creates its authored nameplate"), Label)) return false;
	TestNotNull(TEXT("The nameplate is a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(Label->GetClass()));
	TestEqual(TEXT("An empty drop starts hidden"), Label->GetVisibility(), ESlateVisibility::Collapsed);

	const auto* Name = Cast<UTextBlock>(Label->GetWidgetFromName(TEXT("ItemName")));
	if (!TestNotNull(TEXT("The nameplate has an authored text control"), Name)) return false;
	auto* Item = NewObject<UASItemDefinition>();
	Item->ItemId = TEXT("DroppedNameTestItem");
	Item->DisplayName = FText::FromString(TEXT("Test item"));
	Item->ItemType = EASItemType::CraftingMaterial;
	Item->MaxStackSize = 10;
	TestEqual(TEXT("Grant a stack to the drop"), Drop->GetLootInventory()->AddItem(Item, 2), 2);
	TestEqual(TEXT("The label preserves stacked quantities"), Name->GetText().ToString(), FString(TEXT("Test item x2")));
	TestEqual(TEXT("The label is visible once populated"), Label->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("Uncommon names remain white"), Name->GetColorAndOpacity().GetSpecifiedColor() == FLinearColor::White);
	const auto* DropMesh = Drop->FindComponentByClass<UStaticMeshComponent>();
	if (!TestNotNull(TEXT("The drop has a mesh"), DropMesh)) return false;
	TestTrue(TEXT("The small fallback keeps its authored scale"), DropMesh->GetRelativeScale3D().Equals(FVector(0.2)));

	UStaticMesh* OversizedMesh = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Resources/Items/Mesh/Weapons/SM_Item_SniperRifle.SM_Item_SniperRifle"));
	if (!TestNotNull(TEXT("The oversized rifle mesh loads"), OversizedMesh)) return false;
	const FBox RifleBounds = OversizedMesh->GetBoundingBox();
	const double Limit = GetDefault<UASLootSettings>()->MaxDroppedItemDimension;
	TestTrue(TEXT("The rifle exceeds the limit at the original 2x scale"), RifleBounds.GetSize().GetMax() * 2.0 > Limit);
	Item->WorldMesh = OversizedMesh;
	Drop->GetLootInventory()->AddItem(Item);
	const FVector CappedScale = DropMesh->GetRelativeScale3D();
	const FBox CappedBounds = RifleBounds.TransformBy(DropMesh->GetComponentTransform());
	TestTrue(TEXT("The longest dropped mesh dimension equals the configured world limit"),
		FMath::IsNearlyEqual(CappedBounds.GetSize().GetMax(), Limit, 0.01));
	TestTrue(TEXT("The drop retains its aspect ratio"), CappedScale.Equals(FVector(CappedScale.X)));
	Drop->GetLootInventory()->AddItem(Item);
	TestTrue(TEXT("Refreshing a stack keeps its capped scale"), DropMesh->GetRelativeScale3D().Equals(CappedScale));

	TArray<FLinearColor> Colors;
	for (const EASLootRarity Rarity : {EASLootRarity::Rare, EASLootRarity::Epic, EASLootRarity::Legendary})
	{
		Item->Rarity = Rarity;
		Drop->GetLootInventory()->AddItem(Item);
		const FLinearColor Color = Name->GetColorAndOpacity().GetSpecifiedColor();
		Colors.AddUnique(Color);
		TestTrue(TEXT("The nameplate uses a lighter color than the original rarity accent"),
			Color.GetLuminance() > GetLootRarityColor(Rarity).GetLuminance());
	}
	TestEqual(TEXT("Each colored rarity has distinct text"), Colors.Num(), 3);

	uint64 TestFrame = GFrameCounter;
	const auto AdvanceTimers = [World, &TestFrame](float DeltaTime)
	{
		TGuardValue<uint64> Frame(GFrameCounter, ++TestFrame);
		World->GetTimerManager().Tick(DeltaTime);
	};
	AdvanceTimers(0.0f);
	AdvanceTimers(2.99f);
	TestEqual(TEXT("The nameplate is visible just before three seconds"), Label->GetVisibility(), ESlateVisibility::Visible);
	Drop->GetLootInventory()->AddItem(Item);
	AdvanceTimers(0.02f);
	TestEqual(TEXT("The nameplate hides after three seconds even if its stack changed"),
		Label->GetVisibility(), ESlateVisibility::Collapsed);

	const auto SetAlt = [Player, Interaction](const FKey& Key, bool bDown)
	{
		FInputKeyEventArgs Input;
		Input.Key = Key;
		Input.Event = bDown ? IE_Pressed : IE_Released;
		Input.AmountDepressed = bDown ? 1.0f : 0.0f;
		static_cast<APlayerController*>(Player)->InputKey(Input);
		Player->PlayerInput->ProcessInputStack({}, 0.016f, false);
		static_cast<UActorComponent*>(Interaction)->TickComponent(0.016f, LEVELTICK_All, nullptr);
	};
	SetAlt(EKeys::LeftAlt, true);
	TestEqual(TEXT("Holding Alt reveals an expired nameplate"), Label->GetVisibility(), ESlateVisibility::Visible);
	SetAlt(EKeys::LeftAlt, false);
	TestEqual(TEXT("Releasing Alt hides an expired nameplate"), Label->GetVisibility(), ESlateVisibility::Collapsed);
	Interaction->ToggleDroppedItemNames();
	TestEqual(TEXT("Always-show reveals expired nameplates"), Label->GetVisibility(), ESlateVisibility::Visible);
	SetAlt(EKeys::RightAlt, true);
	SetAlt(EKeys::RightAlt, false);
	TestEqual(TEXT("Releasing Alt keeps always-show active"), Label->GetVisibility(), ESlateVisibility::Visible);
	SetAlt(EKeys::RightAlt, true);
	Interaction->ToggleDroppedItemNames();
	TestEqual(TEXT("Turning off always-show keeps a held Alt reveal active"), Label->GetVisibility(), ESlateVisibility::Visible);
	SetAlt(EKeys::RightAlt, false);
	TestEqual(TEXT("Releasing Alt ends the last reveal"), Label->GetVisibility(), ESlateVisibility::Collapsed);
	return true;
}

#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMatchmakingBrowserTest,
	"ApocalypseSurvival.UI.Matchmaking.RoomBrowser",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMatchmakingBrowserTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("MatchmakingBrowserTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	ON_SCOPE_EXIT
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	APlayerController* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Local player"), Local) || !TestNotNull(TEXT("Local controller"), Player)) return false;
	Player->SetPlayer(Local);
	const UASFrontendSettings* Settings = GetDefault<UASFrontendSettings>();
	const TSubclassOf<UUserWidget> BrowserClass = Settings->RoomBrowserWidgetClass.LoadSynchronous();
	if (!TestNotNull(TEXT("Configured room browser class"), BrowserClass.Get())) return false;
	TestTrue(TEXT("Browser layout is authored in a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(BrowserClass.Get()) != nullptr);
	UASMatchmakingWindowWidget* Window = CreateWidget<UASMatchmakingWindowWidget>(Player, Settings->MatchmakingWindowClass.LoadSynchronous());
	if (!TestNotNull(TEXT("Configured matchmaking window"), Window)) return false;
	const TSharedRef<SWidget> WindowSlate = Window->TakeWidget();
	UASSessionSubsystem* Sessions = Instance->GetSubsystem<UASSessionSubsystem>();
	if (!TestNotNull(TEXT("Session subsystem"), Sessions)) return false;
	const FText RecoveryNotice = FText::FromString(TEXT("The connection to the host was lost."));
	Sessions->ReturnToMenuMessage = RecoveryNotice;
	if (!TestTrue(TEXT("Configured matchmaking browser opens"), Window->SetContentClass(BrowserClass))) return false;
	WindowSlate->SlatePrepass();
	const UNamedSlot* ContentSlot = Cast<UNamedSlot>(Window->GetWidgetFromName(TEXT("ContentSlot")));
	UASMatchmakingBrowserWidget* Browser = ContentSlot ? Cast<UASMatchmakingBrowserWidget>(ContentSlot->GetContent()) : nullptr;
	if (!TestNotNull(TEXT("Dedicated room browser"), Browser)) return false;
	const UTextBlock* Notice = Cast<UTextBlock>(Browser->GetWidgetFromName(TEXT("ConnectionStatusText")));
	if (!TestNotNull(TEXT("Connection notice"), Notice)) return false;
	TestTrue(TEXT("Matchmaking displays the recovery notice"), Notice->GetText().EqualTo(RecoveryNotice));
	TestEqual(TEXT("A recovery notice is visible"), Notice->GetVisibility(), ESlateVisibility::HitTestInvisible);
	const UBorder* Frame = Cast<UBorder>(Window->GetWidgetFromName(TEXT("WindowFrame")));
	const UVerticalBox* Layout = Frame ? Cast<UVerticalBox>(Frame->GetContent()) : nullptr;
	const UTextBlock* Footer = Layout ? Cast<UTextBlock>(Layout->GetChildAt(Layout->GetChildrenCount() - 1)) : nullptr;
	if (Footer) TestEqual(TEXT("The old ESC footer does not take up space"), Footer->GetVisibility(), ESlateVisibility::Collapsed);
	UWidgetSwitcher* Pages = Cast<UWidgetSwitcher>(Browser->GetWidgetFromName(TEXT("ScreenSwitcher")));
	UButton* OpenCreate = Cast<UButton>(Browser->GetWidgetFromName(TEXT("OpenCreateButton")));
	UButton* OpenJoin = Cast<UButton>(Browser->GetWidgetFromName(TEXT("OpenJoinButton")));
	UButton* Back = Cast<UButton>(Browser->GetWidgetFromName(TEXT("BackButton")));
	UButton* CreateBack = Cast<UButton>(Browser->GetWidgetFromName(TEXT("CreateBackButton")));
	const UButton* Close = Cast<UButton>(Window->GetWidgetFromName(TEXT("CloseButton")));
	if (!TestNotNull(TEXT("Matchmaking pages"), Pages) || !TestNotNull(TEXT("Open create page"), OpenCreate)
		|| !TestNotNull(TEXT("Open join page"), OpenJoin) || !TestNotNull(TEXT("Back button"), Back)
		|| !TestNotNull(TEXT("Create page back button"), CreateBack)
		|| !TestNotNull(TEXT("Window close button"), Close)) return false;
	TestEqual(TEXT("Close uses the same background as secondary actions"), Close->GetStyle().Normal.TintColor.GetSpecifiedColor(),
		Back->GetStyle().Normal.TintColor.GetSpecifiedColor());
	TestEqual(TEXT("The action menu is the initial page"), Pages->GetActiveWidgetIndex(), 0);
	TestEqual(TEXT("The join back button is hidden on the action menu"), Back->GetVisibility(), ESlateVisibility::Collapsed);
	OpenCreate->OnClicked.Broadcast();
	TestEqual(TEXT("Selecting create opens its form"), Pages->GetActiveWidgetIndex(), 1);
	TestEqual(TEXT("The create form uses its own back action"), Back->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("The create form back action is visible"), CreateBack->GetVisibility(), ESlateVisibility::Visible);
	Browser->HostRoom(TEXT("   "), false, FString());
	TestTrue(TEXT("The create form renders the ViewModel's lobby name validation"), Notice->GetText().ToString().Contains(TEXT("로비 이름")));
	Browser->HostRoom(TEXT("Valid room"), true, TEXT("12a4"));
	TestTrue(TEXT("The create form renders the ViewModel's password validation"), Notice->GetText().ToString().Contains(TEXT("숫자 4자리")));
	TestFalse(TEXT("Invalid inputs leave the form available for retry"), Browser->bIsHosting);
	CreateBack->OnClicked.Broadcast();
	TestEqual(TEXT("The create page back button returns to the action menu"), Pages->GetActiveWidgetIndex(), 0);
	OpenCreate->OnClicked.Broadcast();
	const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
	const FKeyEvent HeldEscape(EKeys::Escape, FModifierKeysState(), 0, true, 0, 0);
	TestTrue(TEXT("A repeated Escape press is handled"), WindowSlate->OnPreviewKeyDown(FGeometry(), HeldEscape).IsEventHandled());
	TestEqual(TEXT("A repeated Escape press does not navigate"), Pages->GetActiveWidgetIndex(), 1);
	TestTrue(TEXT("Escape is handled by the matchmaking window"), WindowSlate->OnPreviewKeyDown(FGeometry(), Escape).IsEventHandled());
	TestEqual(TEXT("Escape returns from the create form to the action menu"), Pages->GetActiveWidgetIndex(), 0);
	TestFalse(TEXT("The action menu has no further browser page to return to"), Browser->HandleBackRequest());
	OpenJoin->OnClicked.Broadcast();
	TestEqual(TEXT("The join page retains its back action"), Back->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("Escape is handled on the join page"), WindowSlate->OnPreviewKeyDown(FGeometry(), Escape).IsEventHandled());
	TestEqual(TEXT("Escape returns from the join page to the action menu"), Pages->GetActiveWidgetIndex(), 0);
	OpenJoin->OnClicked.Broadcast();
	UASJoinRoomWidget* Join = Cast<UASJoinRoomWidget>(Pages->GetActiveWidget());
	if (!TestNotNull(TEXT("Selecting join opens the room browser"), Join)
		|| !TestNotNull(TEXT("The room browser uses a scroll box"), Join->RoomList.Get())) return false;
	TestTrue(TEXT("The join page has its own Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(Join->GetClass()) != nullptr);
	TestNull(TEXT("The native browser has no room dropdown"), Join->GetWidgetFromName(TEXT("RoomComboBox")));
	const UWidget* JoinFooter = Join->GetWidgetFromName(TEXT("JoinRoomFooter"));
	if (!TestNotNull(TEXT("Join page footer"), JoinFooter)
		|| !TestNotNull(TEXT("Selected room join button"), Join->JoinRoomButton.Get())) return false;
	TestEqual(TEXT("The selected room join action belongs to the footer"),
		static_cast<const UWidget*>(Join->JoinRoomButton->GetParent()->GetParent()), JoinFooter);

	TArray<FASSessionSearchResult> Results;
	for (int32 Index = 0; Index < 60; ++Index)
	{
		FASSessionSearchResult& Room = Results.AddDefaulted_GetRef();
		Room.Index = Index * 2 + 9;
		Room.RoomName = Index < 2 ? TEXT("Co-op night") : FString::Printf(TEXT("Room %d"), Index);
		Room.MaxPlayers = UASSessionSubsystem::MaxRoomPlayers;
		Room.CurrentPlayers = Index == 0 ? UASSessionSubsystem::MaxRoomPlayers : 2;
		Room.bRequiresPassword = Index == 1;
	}
	UASJoinRoomViewModel* JoinModel = Join->JoinRoomViewModel;
	if (!TestNotNull(TEXT("Active join page ViewModel"), JoinModel)) return false;
	if (!TestEqual(TEXT("The nested join page uses the owning session subsystem"), JoinModel->SessionSubsystem.Get(), Sessions)
		|| !TestNotNull(TEXT("Configured room row class"), Join->GetClass()->GetDefaultObject<UASJoinRoomWidget>()->RoomRowClass.Get())) return false;
	JoinModel->bSearching = true;
	Sessions->OnSessionsFound.Broadcast(true, Results);
	TestEqual(TEXT("The join model receives the session results"), JoinModel->GetAvailableRooms().Num(), Results.Num());
	TestEqual(TEXT("The join view receives the published results"), Join->AvailableRooms.Num(), Results.Num());
	if (!TestEqual(TEXT("All results are added to the scrolling list"), Join->RoomList->GetChildrenCount(), Results.Num())) return false;
	TestTrue(TEXT("Room list entries use a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(Join->RoomRows[0]->GetClass()) != nullptr);
	CastChecked<UButton>(Join->RoomRows[0]->GetRootWidget())->OnClicked.Broadcast();
	TestFalse(TEXT("Full rooms cannot be joined"), Join->JoinRoomButton->GetIsEnabled());
	UButton* ProtectedRoomButton = CastChecked<UButton>(Join->RoomRows[1]->GetRootWidget());
	const FSlateBrush UnselectedBrush = ProtectedRoomButton->GetStyle().Normal;
	ProtectedRoomButton->OnClicked.Broadcast();
	TestTrue(TEXT("Selection applies the row Blueprint's selected style"), ProtectedRoomButton->GetStyle().Normal != UnselectedBrush);
	TestEqual(TEXT("Duplicate room names preserve the selected search index"), JoinModel->Presentation.SelectedRoomIndex, Results[1].Index);
	TestEqual(TEXT("Protected rooms prompt for a password"), Join->PasswordTextBox->GetVisibility(), ESlateVisibility::Visible);
	Join->JoinSelectedRoom();
	TestTrue(TEXT("Joining a protected room with no password displays the ViewModel error"),
		JoinModel->Presentation.Status.ToString().Contains(TEXT("비밀번호")));
	auto EnterFilter = [Join](const TCHAR* Value)
	{
		const FText Text = FText::FromString(Value);
		Join->FilterTextBox->SetText(Text);
		// Programmatic SetText does not emit the edit event produced by keyboard input.
		Join->FilterTextBox->OnTextChanged.Broadcast(Text);
	};
	EnterFilter(TEXT("Co-op"));
	TestEqual(TEXT("Filtering keeps matching rooms"), Join->RoomList->GetChildrenCount(), 2);
	TestEqual(TEXT("Filtering preserves a visible selection"), JoinModel->Presentation.SelectedRoomIndex, Results[1].Index);
	EnterFilter(TEXT("no such room"));
	TestEqual(TEXT("Filtering clears a hidden selection"), JoinModel->Presentation.SelectedRoomIndex, INDEX_NONE);
	TestFalse(TEXT("A hidden room cannot be joined"), Join->JoinRoomButton->GetIsEnabled());
	Join->RoomCodeTextBox->SetText(FText::FromString(TEXT("123")));
	Join->JoinRoomByCode();
	TestTrue(TEXT("A failed code join renders the session validation and allows retry"),
		JoinModel->Presentation.bIdle && JoinModel->Presentation.Status.ToString().Contains(TEXT("6자리")));
	Back->OnClicked.Broadcast();
	TestEqual(TEXT("Back from the room list returns to the action menu"), Pages->GetActiveWidgetIndex(), 0);
	auto ContrastRatio = [](const FLinearColor& First, const FLinearColor& Second)
	{
		const float FirstLuminance = First.GetLuminance();
		const float SecondLuminance = Second.GetLuminance();
		return (FMath::Max(FirstLuminance, SecondLuminance) + .05f) / (FMath::Min(FirstLuminance, SecondLuminance) + .05f);
	};
	const auto* JoinBackLabel = Cast<UTextBlock>(Browser->GetWidgetFromName(TEXT("JoinBackLabel")));
	if (!TestNotNull(TEXT("Join back action label"), JoinBackLabel)) return false;
	for (const UButton* Button : {OpenCreate, OpenJoin, Back})
	{
		const UTextBlock* Label = JoinBackLabel;
		if (Button != Back)
		{
			const auto* CardLabels = Cast<UVerticalBox>(Button->GetContent());
			if (!TestNotNull(TEXT("Matchmaking card label column"), CardLabels)) return false;
			Label = Cast<UTextBlock>(CardLabels->GetChildAt(0));
			if (!TestNotNull(TEXT("Matchmaking card title"), Label)) return false;
		}
		const FLinearColor LabelColor = Label->GetColorAndOpacity().GetSpecifiedColor();
		TestTrue(TEXT("Matchmaking action labels contrast with the button background"),
			ContrastRatio(LabelColor, Button->GetStyle().Normal.TintColor.GetSpecifiedColor()) >= 4.5f);
	}
	const FEditableTextBoxStyle& InputStyle = Join->FilterTextBox->GetWidgetStyle();
	TestTrue(TEXT("Room search text contrasts with the input background"), ContrastRatio(InputStyle.ForegroundColor.GetSpecifiedColor(),
		InputStyle.BackgroundImageNormal.TintColor.GetSpecifiedColor()) >= 4.5f);

	const FLinearColor CreateColor = OpenCreate->GetStyle().Normal.TintColor.GetSpecifiedColor();
	const FLinearColor BackColor = Back->GetStyle().Normal.TintColor.GetSpecifiedColor();
	const TSubclassOf<UUserWidget> RoomClass = Settings->RoomLobbyWidgetClass.LoadSynchronous();
	TestTrue(TEXT("Lobby layout is authored in a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(RoomClass.Get()) != nullptr);
	if (!TestTrue(TEXT("The matchmaking window can open the room"), Window->SetContentClass(RoomClass))) return false;
	WindowSlate->SlatePrepass();
	const UASLobbyWidget* Room = Cast<UASLobbyWidget>(ContentSlot->GetContent());
	if (!TestNotNull(TEXT("Configured room content"), Room)) return false;
	const UButton* Start = Cast<UButton>(Room->GetWidgetFromName(TEXT("StartGameButton")));
	const UButton* Leave = Cast<UButton>(Room->GetWidgetFromName(TEXT("LeaveRoomButton")));
	if (!TestNotNull(TEXT("Room start button"), Start) || !TestNotNull(TEXT("Room leave button"), Leave)) return false;
	TestEqual(TEXT("Room start matches the browser's primary action"), Start->GetStyle().Normal.TintColor.GetSpecifiedColor(), CreateColor);
	TestEqual(TEXT("Room leave matches the browser's secondary action"), Leave->GetStyle().Normal.TintColor.GetSpecifiedColor(), BackColor);
	TestEqual(TEXT("Start remains hidden for non-hosts"), Start->GetVisibility(), ESlateVisibility::Collapsed);

	UScrollBox* Players = Cast<UScrollBox>(Room->GetWidgetFromName(TEXT("PlayerList")));
	AASLobbyGameState* LobbyState = World->SpawnActor<AASLobbyGameState>();
	if (!TestNotNull(TEXT("Room participant list"), Players) || !TestNotNull(TEXT("Room game state"), LobbyState)) return false;
	World->SetGameState(LobbyState);
	FASLobbyPlayerInfo Host;
	Host.PlayerId = 1;
	Host.PlayerName = TEXT("Host");
	Host.bIsHost = true;
	FASLobbyPlayerInfo Guest;
	Guest.PlayerId = 2;
	Guest.PlayerName = TEXT("Guest");
	Guest.bIsReady = true;
	LobbyState->UpdateLobby({Guest, Host}, false, false);
	if (!TestEqual(TEXT("Both participants have a profile row"), Players->GetChildrenCount(), 2)) return false;
	UASLobbyPartyMemberWidget* HostRow = Cast<UASLobbyPartyMemberWidget>(Players->GetChildAt(0));
	const UASLobbyPartyMemberWidget* GuestRow = Cast<UASLobbyPartyMemberWidget>(Players->GetChildAt(1));
	if (!TestNotNull(TEXT("Host profile row"), HostRow) || !TestNotNull(TEXT("Guest profile row"), GuestRow)) return false;
	TestTrue(TEXT("Participant cards use a Widget Blueprint"), Cast<UWidgetBlueprintGeneratedClass>(HostRow->GetClass()) != nullptr);
	const UTextBlock* Initial = Cast<UTextBlock>(HostRow->GetWidgetFromName(TEXT("ProfileFallback")));
	const UImage* Picture = Cast<UImage>(HostRow->GetWidgetFromName(TEXT("ProfileImage")));
	const UTextBlock* GuestCheck = Cast<UTextBlock>(GuestRow->GetWidgetFromName(TEXT("ReadyCheck")));
	const UTextBlock* HostCheck = Cast<UTextBlock>(HostRow->GetWidgetFromName(TEXT("ReadyCheck")));
	const UBorder* GuestBadge = Cast<UBorder>(GuestRow->GetWidgetFromName(TEXT("ReadyBadge")));
	const UBorder* HostBadge = Cast<UBorder>(HostRow->GetWidgetFromName(TEXT("ReadyBadge")));
	const UTextBlock* GuestReady = Cast<UTextBlock>(GuestRow->GetWidgetFromName(TEXT("ReadyStateText")));
	if (!TestNotNull(TEXT("Portrait fallback"), Initial) || !TestNotNull(TEXT("Profile picture"), Picture)
		|| !TestNotNull(TEXT("Ready check"), GuestCheck) || !TestNotNull(TEXT("Pending check"), HostCheck)
		|| !TestNotNull(TEXT("Ready badge"), GuestBadge) || !TestNotNull(TEXT("Pending badge"), HostBadge)
		|| !TestNotNull(TEXT("Ready label"), GuestReady)) return false;
	TestEqual(TEXT("The host is listed first and shows an initial without a picture"), Initial->GetText().ToString(), FString(TEXT("H")));
	TestEqual(TEXT("Fallback is visible without a picture"), Initial->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("Ready participant has a visible check"), GuestCheck->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("Waiting participant has no check"), HostCheck->GetVisibility(), ESlateVisibility::Collapsed);
	TestTrue(TEXT("The ready badge is brighter than the waiting badge"), GuestBadge->GetBrushColor().GetLuminance() > HostBadge->GetBrushColor().GetLuminance());
	TestTrue(TEXT("The ready badge text has sufficient contrast"),
		ContrastRatio(GuestReady->GetColorAndOpacity().GetSpecifiedColor(), GuestBadge->GetBrushColor()) >= 4.5f);

	FASLobbyPartyMember LoadedMember;
	LoadedMember.Name = FText::FromString(Host.PlayerName);
	LoadedMember.Picture = NewObject<UTexture2D>();
	HostRow->SetMember(LoadedMember);
	TestTrue(TEXT("A loaded picture appears in the existing profile row"), Picture->GetBrush().GetResourceObject() == LoadedMember.Picture.Get());
	TestEqual(TEXT("Loaded portrait hides the initial"), Initial->GetVisibility(), ESlateVisibility::Collapsed);
	TestEqual(TEXT("Loaded portrait is visible"), Picture->GetVisibility(), ESlateVisibility::HitTestInvisible);
	Host.bIsReady = true;
	LobbyState->UpdateLobby({Host}, true, false);
	TestEqual(TEXT("Departing participant is removed"), Players->GetChildrenCount(), 1);
	TestEqual(TEXT("Ready updates the existing row"), HostCheck->GetVisibility(), ESlateVisibility::HitTestInvisible);

	TestTrue(TEXT("The room can be replaced by the browser"), Window->SetContentClass(BrowserClass));
	const UASMatchmakingBrowserWidget* ReturnedBrowser = Cast<UASMatchmakingBrowserWidget>(ContentSlot->GetContent());
	const UWidgetSwitcher* ReturnedPages = ReturnedBrowser ? Cast<UWidgetSwitcher>(ReturnedBrowser->GetWidgetFromName(TEXT("ScreenSwitcher"))) : nullptr;
	if (!TestNotNull(TEXT("Returned browser pages"), ReturnedPages)) return false;
	TestEqual(TEXT("Returning opens the create and join choices"), ReturnedPages->GetActiveWidgetIndex(), 0);
	return true;
}

#endif
