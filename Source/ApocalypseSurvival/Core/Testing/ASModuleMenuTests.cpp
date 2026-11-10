#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/UI/ASModuleMenuWidget.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ViewModels/ASModuleLoadoutViewModel.h"
#include "Slate/SGameLayerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleMenuFlowTest,
	"ApocalypseSurvival.Modules.Menu.LobbyEditAndMatchLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASModuleMenuFlowTest::RunTest(const FString& Parameters)
{
	UASModuleSettings* Settings = GetMutableDefault<UASModuleSettings>();
	// All grants/equipment writes go to an isolated test profile, never the player's real save.
	const FString Prefix = TEXT("ModuleMenuTest_") + FGuid::NewGuid().ToString();
	TGuardValue<FString> SavePrefix(Settings->SaveSlotPrefix, Prefix);
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("ModuleMenuTest")));
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	AASLobbyPlayerController* Player = World->SpawnActor<AASLobbyPlayerController>();
	AASLobbyGameState* Lobby = World->SpawnActor<AASLobbyGameState>();
	World->SetGameState(Lobby);
	AASPlayerState* State = World->SpawnActor<AASPlayerState>();
	Player->SetPlayer(Local);
	Player->SetPlayerState(State);
	State->SetOwner(Player);
	UASModuleCollectionSubsystem* Collection = Local->GetSubsystem<UASModuleCollectionSubsystem>();
	UASModuleMenuSubsystem* Menu = Local->GetSubsystem<UASModuleMenuSubsystem>();
	UASUIManagerSubsystem* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
	FASModuleInstanceData Module;
	FRandomStream Random(7);
	TestTrue(TEXT("Module reward generated"), Settings->GenerateInstance(TEXT("OutputAmplifier"), 0, Random, Module, Error));
	TestTrue(TEXT("Reward granted to isolated test profile"), Collection->GrantModuleInstance(Module, Error));
	TestTrue(TEXT("Waiting lobby is editable"), Menu->CanEditLoadout(Player));
	TestTrue(TEXT("Owned module can be equipped in waiting lobby"), Collection->EquipModule(0, Module.InstanceId, Error));
	TestFalse(TEXT("Unknown instance is rejected"), Collection->EquipModule(1, FGuid::NewGuid(), Error));
	TestFalse(TEXT("Duplicate module cannot occupy another slot"), Collection->EquipModule(1, Module.InstanceId, Error));
	Menu->ToggleModuleMenu();
	TestNotNull(TEXT("Menu opens over lobby UI"), UI->GetScreen(TEXT("ModuleMenu")));
	UASModuleMenuWidget* Panel = Cast<UASModuleMenuWidget>(UI->GetScreen(TEXT("ModuleMenu")));
	UASModuleLoadoutWidget* SharedDisplay = Panel ? Panel->GetLoadoutWidget() : nullptr;
	if (TestNotNull(TEXT("Menu embeds the existing loadout widget"), SharedDisplay))
	{
		UASModuleLoadoutViewModel* ViewModel = SharedDisplay->GetViewModel();
		if (TestNotNull(TEXT("Existing display uses its existing view model"), ViewModel))
		{
			TestTrue(TEXT("Lobby uses a local preview"), ViewModel->IsPreviewingLoadout());
			TestTrue(TEXT("Preview displays the saved module before server handoff"), ViewModel->Presentation.Slots[0].bEquipped);
			TestTrue(TEXT("Lobby unequip succeeds"), Collection->EquipModule(0, FGuid(), Error));
			TestFalse(TEXT("Shared display updates immediately on local unequip"), ViewModel->Presentation.Slots[0].bEquipped);
			TestTrue(TEXT("Lobby re-equip succeeds"), Collection->EquipModule(0, Module.InstanceId, Error));
			TestTrue(TEXT("Shared display updates immediately on local re-equip"), ViewModel->Presentation.Slots[0].bEquipped);
			TestEqual(TEXT("Changing equipment reuses the same display instance"), Panel->GetLoadoutWidget(), SharedDisplay);
		}
	}
	Menu->ToggleModuleMenu();
	TestNull(TEXT("Same shortcut toggles the menu closed"), UI->GetScreen(TEXT("ModuleMenu")));
	const int32 BeforeCheat = Collection->GetOwnedModules().Num();
	TestFalse(TEXT("Random module cheat rejects zero quantity"), UASCheatManager::GiveRandomModulesToPlayer(Player, 0, Error));
	TestFalse(TEXT("Random module cheat rejects excessive quantity"), UASCheatManager::GiveRandomModulesToPlayer(Player, 101, Error));
	TestEqual(TEXT("Rejected cheat leaves collection unchanged"), Collection->GetOwnedModules().Num(), BeforeCheat);
	TestTrue(TEXT("Random module cheat grants to lobby player"), UASCheatManager::GiveRandomModulesToPlayer(Player, 10, Error));
	TestEqual(TEXT("Requested number of modules is granted"), Collection->GetOwnedModules().Num(), BeforeCheat + 10);
	TSet<FGuid> UniqueInstances;
	for (const FASModuleInstanceData& Reward : Collection->GetOwnedModules())
	{
		TestTrue(TEXT("Random cheat rewards pass loadout validation"), Settings->ResolveInstanceLoadout({Reward}, Error));
		TestTrue(TEXT("Random rewards use configured zero or one option"), Reward.Options.Num() <= 1);
		UniqueInstances.Add(Reward.InstanceId);
	}
	TestEqual(TEXT("Every random reward has a distinct identity"), UniqueInstances.Num(), BeforeCheat + 10);
	TestEqual(TEXT("Cheat does not replace current equipment"), Collection->GetEquippedModules()[0].InstanceId, Module.InstanceId);
	TestTrue(TEXT("Random rewards can be reloaded from the test save"), Collection->LoadProfile(Error));
	TestEqual(TEXT("Random rewards persist in the collection"), Collection->GetOwnedModules().Num(), BeforeCheat + 10);
	if (FSlateApplication::IsInitialized() && Local->GetSlateUser())
	{
		const FKeyEvent Key(EKeys::U, FModifierKeysState(), Local->GetSlateUser()->GetUserIndex(), false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Key);
		TestNotNull(TEXT("U key opens menu in UI-only input mode"), UI->GetScreen(TEXT("ModuleMenu")));
		FSlateApplication::Get().ProcessKeyDownEvent(Key);
		TestNull(TEXT("U key also closes menu in UI-only input mode"), UI->GetScreen(TEXT("ModuleMenu")));
	}

	UASPlayerProfileComponent* Profile = State->FindComponentByClass<UASPlayerProfileComponent>();
	TestTrue(TEXT("Server imports trusted co-op profile"), Profile->InitializeProfile(FASQuestSaveData(), { Module.ModuleId }, Error));
	struct FSubmitParams { TArray<FASModuleInstanceData> Equipped; } Params { Collection->GetEquippedModules() };
	UFunction* Submit = Profile->FindFunction(TEXT("ServerUpdateLobbyModules"));
	if (TestNotNull(TEXT("Lobby equipment RPC"), Submit)) Profile->ProcessEvent(Submit, &Params);
	TestTrue(TEXT("Server receives the lobby equipment"), State->GetModuleComponent()->HasConfiguredLoadout());
	TestEqual(TEXT("Server equipment matches local choice"), State->GetModuleComponent()->GetEquippedModules()[0].InstanceId, Module.InstanceId);
	AASPlayerState* Destination = World->SpawnActor<AASPlayerState>();
	State->CopyProperties(Destination);
	TestEqual(TEXT("Travel preserves equipment"), Destination->GetModuleComponent()->GetEquippedModules()[0].InstanceId, Module.InstanceId);

	Lobby->bGameStarting = true;
	Lobby->LobbyPhase = EASLobbyPhase::CharacterSelection;
	Lobby->OnLobbyStateChanged.Broadcast();
	TestFalse(TEXT("Game start locks editor"), Menu->CanEditLoadout(Player));
	TestFalse(TEXT("Backend refuses unequip after start"), Collection->EquipModule(0, FGuid(), Error));
	Params.Equipped.Reset();
	if (Submit) Profile->ProcessEvent(Submit, &Params);
	TestEqual(TEXT("Server refuses late lobby edits"), State->GetModuleComponent()->GetEquippedModules()[0].InstanceId, Module.InstanceId);
	Menu->ToggleModuleMenu();
	TestNotNull(TEXT("Locked equipment window remains available"), UI->GetScreen(TEXT("ModuleMenu")));
	Panel = Cast<UASModuleMenuWidget>(UI->GetScreen(TEXT("ModuleMenu")));
	SharedDisplay = Panel ? Panel->GetLoadoutWidget() : nullptr;
	if (TestNotNull(TEXT("Locked menu also uses the existing display"), SharedDisplay))
	{
		UASModuleLoadoutViewModel* ViewModel = SharedDisplay->GetViewModel();
		if (TestNotNull(TEXT("Locked display view model"), ViewModel))
		{
			TestFalse(TEXT("Started game displays server equipment instead of local preview"), ViewModel->IsPreviewingLoadout());
			TestTrue(TEXT("Server equipment is visible through the shared display"), ViewModel->Presentation.Slots[0].bEquipped);
		}
	}
	Menu->CloseModuleMenu();
	World->SetGameState(nullptr);
	TestFalse(TEXT("Gameplay without lobby state is read-only"), Menu->CanEditLoadout(Player));
	TestFalse(TEXT("Backend rejects changes outside lobby"), Collection->EquipModule(0, FGuid(), Error));
	Menu->ToggleModuleMenu();
	TestNotNull(TEXT("Equipment can still be viewed outside lobby"), UI->GetScreen(TEXT("ModuleMenu")));
	Menu->CloseModuleMenu();
	TestTrue(TEXT("Random module cheat also works outside lobby"), UASCheatManager::GiveRandomModulesToPlayer(Player, 1, Error));
	TestEqual(TEXT("In-game grant does not change active server equipment"), State->GetModuleComponent()->GetEquippedModules()[0].InstanceId, Module.InstanceId);
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	UGameplayStatics::DeleteGameInSlot(Prefix + TEXT("_0"), 0);
	return true;
}

#endif
