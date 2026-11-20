#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ASInGameMenuWidget.h"
#include "Core/UI/ASDeveloperMenuWidget.h"
#include "Core/UI/ASLeaveRoomConfirmationWidget.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Slate/SGameLayerManager.h"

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
				UUserWidget* Popup = UI->OpenScreen(TEXT("Popup"), UASLeaveRoomConfirmationWidget::StaticClass(), 200);
				if (TestNotNull(TEXT("Popup opens"), Popup))
				{
					Popup->RemoveFromParent();
					TestNull(TEXT("Self-closed popup is no longer open"), UI->GetScreen(TEXT("Popup")));
					TestEqual(TEXT("Underlying menu stays open"), UI->GetScreen(TEXT("Menu")), Menu);
					UI->OpenScreen(TEXT("Popup"), UASLeaveRoomConfirmationWidget::StaticClass(), 200);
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
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	AASPlayerController* Player = World->SpawnActor<AASPlayerController>(ControllerClass);
	if (TestNotNull(TEXT("Local player"), Local) && TestNotNull(TEXT("Gameplay controller"), Player))
	{
		Player->SetPlayer(Local);
		UASInGameMenuWidget* Menu = CreateWidget<UASInGameMenuWidget>(Player, UASInGameMenuWidget::StaticClass());
		const TSharedRef<SWidget> MenuSlate = Menu->TakeWidget();
		UWidget* DeveloperButton = Menu->GetWidgetFromName(TEXT("DeveloperModeButton"));
		const bool bEnabled = Local->GetSubsystem<UASLocalSettingsSubsystem>()->IsDeveloperModeEnabled();
		if (TestNotNull(TEXT("Developer button is built"), DeveloperButton))
		{
			TestEqual(TEXT("Developer button follows the saved preference"), DeveloperButton->GetParent()->GetVisibility(),
				bEnabled ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		}
		Menu->OpenSettings();
		UWidgetSwitcher* Pages = CastChecked<UWidgetSwitcher>(Menu->GetWidgetFromName(TEXT("MenuScreenSwitcher")));
		UASSettingsWidget* Panel = Cast<UASSettingsWidget>(Pages->GetActiveWidget());
		if (TestNotNull(TEXT("Gameplay settings blueprint opens from ESC"), Panel))
		{
			UCheckBox* CheckBox = Cast<UCheckBox>(Panel->GetWidgetFromName(TEXT("DeveloperModeCheckBox")));
			if (TestNotNull(TEXT("Developer checkbox is inserted into the authored settings panel"), CheckBox))
			{
				TestEqual(TEXT("Developer checkbox reflects the saved preference"), CheckBox->IsChecked(), bEnabled);
			}
		}

		Player->EnableCheats();
		UASCheatManager* Cheats = Cast<UASCheatManager>(Player->CheatManager);
		Menu->ShowMainMenu();
		if (UButton* Button = Cast<UButton>(DeveloperButton))
		{
			// Exercise the real ESC menu route without changing the user's saved preference.
			Button->GetParent()->SetVisibility(ESlateVisibility::Visible);
			Button->OnClicked.Broadcast();
		}
		UASDeveloperMenuWidget* DeveloperMenu = Cast<UASDeveloperMenuWidget>(Pages->GetActiveWidget());
		if (TestNotNull(TEXT("ESC opens the configured developer menu blueprint"), DeveloperMenu)
			&& TestNotNull(TEXT("Gameplay controller creates its cheat manager"), Cheats))
		{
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
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#endif

#endif
