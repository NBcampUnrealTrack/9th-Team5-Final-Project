#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ASMatchmakingWindowWidget.h"
#include "Core/UI/ASMainMenuWidget.h"
#include "Core/UI/ASLobbyWidget.h"
#include "Core/UI/ASPrivateLobbyPanelWidget.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "UnrealClient.h"
#include "Tests/AutomationCommon.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "Online/OnlineSessionNames.h"
#include "Components/Button.h"
#include "Components/NamedSlot.h"
#include "Components/SizeBox.h"
#include "InputCoreTypes.h"
#include "Interaction/ASLobbyServiceNpc.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Quests/ASQuestComponent.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/Abilities/ASGameplayAbility_CharacterPrimaryAttack.h"
#include "Core/Input/ASInputTags.h"
#include "Skills/ASSkillTags.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerStart.h"
#include "Slate/SGameLayerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASPrivateLobbyTest, "ApocalypseSurvival.Lobby.PrivateHubFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASPrivateLobbyTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("PrivateLobbyTest")));
	UWorld* World = Instance->GetWorld();
	UClass* ModeClass = LoadClass<AASPrivateLobbyGameMode>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Core/Framework/BP_PrivateLobbyGameMode.BP_PrivateLobbyGameMode_C"));
	if (!TestNotNull(TEXT("Authored private lobby GameMode"), ModeClass)) return false;
	World->GetWorldSettings()->DefaultGameMode = ModeClass;
	TestTrue(TEXT("Private lobby recognized before a server GameMode exists"), AASPrivateLobbyGameMode::IsPrivateLobby(World));
	World->SetGameMode(FURL());
	World->InitializeActorsForPlay(FURL());
	World->SpawnActor<APlayerStart>(FVector(0, 0, 150), FRotator::ZeroRotator);
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	if (TestNotNull(TEXT("Local player"), Local) && TestTrue(TEXT("Spawn local controller"), Local->SpawnPlayActor(TEXT(""), Error, World)))
	{
		auto* Player = Cast<AASLobbyPlayerController>(Local->PlayerController);
		auto* Mode = World->GetAuthGameMode<AASPrivateLobbyGameMode>();
		if (TestNotNull(TEXT("Lobby controller supports gameplay"), Player) && TestNotNull(TEXT("Private GameMode"), Mode))
		{
			Mode->RestartPlayer(Player);
			APawn* Pawn = Player->GetPawn();
			TestNotNull(TEXT("Playable character spawns in hub"), Pawn);
			auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
			TestNull(TEXT("Matching is not shown automatically"), UI->GetScreen(TEXT("Matchmaking")));
			TestTrue(TEXT("Module loadout is editable in hub"), UASModuleMenuSubsystem::CanEditLoadout(Player));
			auto* Npc = World->SpawnActor<AASLobbyServiceNpc>();
			if (Pawn)
			{
				Npc->SetActorLocation(Pawn->GetActorLocation() + FVector(500, 0, 0));
				TestFalse(TEXT("Cannot interact beyond NPC range"), Npc->CanInteract_Implementation(Pawn));
				Npc->SetActorLocation(Pawn->GetActorLocation() + FVector(100, 0, 0));
				const FString TravelBefore = World->NextURL;
				Npc->Interact_Implementation(Pawn);
				UUserWidget* Window = UI->GetScreen(TEXT("Matchmaking"));
				TestNotNull(TEXT("NPC opens existing room creation/join UI"), Window);
				TestNotNull(TEXT("Matching uses its own window frame"), Cast<UASMatchmakingWindowWidget>(Window));
				if (Window)
				{
					auto* Content = Cast<UNamedSlot>(Window->GetWidgetFromName(TEXT("ContentSlot")));
					TestNotNull(TEXT("Room browser is embedded in the window"), Content ? Cast<UASMainMenuWidget>(Content->GetContent()) : nullptr);
					auto* Size = Cast<USizeBox>(Window->GetWidgetFromName(TEXT("WindowSize")));
					TestTrue(TEXT("Window has bounded dimensions"), Size && Size->GetWidthOverride() == 1280 && Size->GetHeightOverride() == 800);
				}
				Npc->Interact_Implementation(Pawn);
				TestEqual(TEXT("Repeated interaction reuses the same window"), UI->GetScreen(TEXT("Matchmaking")), Window);
				TestEqual(TEXT("Opening matching does not queue travel"), World->NextURL, TravelBefore);
				TestTrue(TEXT("Opening matching preserves current pawn"), Player->GetPawn() == Pawn);
				if (Window)
					if (auto* Close = Cast<UButton>(Window->GetWidgetFromName(TEXT("CloseButton")))) Close->OnClicked.Broadcast();
				TestNull(TEXT("Closing window returns to hub"), UI->GetScreen(TEXT("Matchmaking")));
				TestFalse(TEXT("Close restores gameplay screen state"), UI->HasOpenScreens());
				Npc->Interact_Implementation(Pawn);
				Window = UI->GetScreen(TEXT("Matchmaking"));
				TestNotNull(TEXT("Matching window reopens from the same NPC"), Window);
				if (Window) TestTrue(TEXT("Esc is handled by the window"), Window->TakeWidget()->OnPreviewKeyDown(FGeometry(), FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0)).IsEventHandled());
				TestNull(TEXT("Esc returns to lobby"), UI->GetScreen(TEXT("Matchmaking")));
				TestTrue(TEXT("Closing preserves the lobby character"), Player->GetPawn() == Pawn);
				if (auto* OnlineService = Online::GetSubsystem(World); OnlineService && OnlineService->GetSubsystemName() == FName(TEXT("NULL")))
				{
					auto Interface = OnlineService->GetSessionInterface();
					FOnlineSessionSettings Settings;
					Settings.NumPublicConnections = 4;
					Settings.bShouldAdvertise = false;
					if (TestTrue(TEXT("Create local-only session fixture"), Interface.IsValid() && Interface->CreateSession(0, NAME_GameSession, Settings)))
					{
						Player->OpenMatchmaking();
						Window = UI->GetScreen(TEXT("Matchmaking"));
						auto* Content = Window ? Cast<UNamedSlot>(Window->GetWidgetFromName(TEXT("ContentSlot"))) : nullptr;
						TestNotNull(TEXT("Joined room opens readiness inside the same window frame"), Content ? Cast<UASLobbyWidget>(Content->GetContent()) : nullptr);
						Player->CloseMatchmaking();
						TestTrue(TEXT("Closing does not leave the room"), Instance->GetSubsystem<UASSessionSubsystem>()->HasActiveRoom());
						Player->OpenMatchmaking();
						TestNotNull(TEXT("Room window can reopen without joining again"), UI->GetScreen(TEXT("Matchmaking")));
						Player->CloseMatchmaking();
						Interface->RemoveNamedSession(NAME_GameSession);
					}
				}
				Npc->Service = EASLobbyService::Characters;
				Npc->Interact_Implementation(Pawn);
				auto* CharacterPanel = Cast<UASPrivateLobbyPanelWidget>(UI->GetScreen(TEXT("PrivateCharacterSelection")));
				if (TestNotNull(TEXT("Character NPC opens character window"), CharacterPanel))
				{
					auto* List = Cast<UVerticalBox>(CharacterPanel->GetWidgetFromName(TEXT("CharacterList")));
					TestTrue(TEXT("Character window has a roster list"), List && List->GetChildrenCount() > 1);
					CharacterPanel->SelectCharacter(1);
					CharacterPanel->ApplyCharacter();
					TestTrue(TEXT("Applying a lobby choice replaces the pawn"), Player->GetPawn() != Pawn);
					Pawn = Player->GetPawn();
					const auto* Expected = Mode->GetCharacterRoster()->GetCharacterAt(1);
					TestTrue(TEXT("Selected character is committed before matchmaking"), Player->GetPlayerState<AASPlayerState>()->GetCharacterDefinition() == Expected);
					auto* Name = Cast<UTextBlock>(CharacterPanel->GetWidgetFromName(TEXT("CharacterNameText")));
					TestTrue(TEXT("Character detail shows selected name"), Name && Name->GetText().EqualTo(Expected->DisplayName));
					auto* Apply = Cast<UButton>(CharacterPanel->GetWidgetFromName(TEXT("ApplyButton")));
					TestTrue(TEXT("Applied character cannot be redundantly applied"), Apply && !Apply->GetIsEnabled());
					// Model a response delayed across closing/reopening the character window.
					const auto PanelClass = CharacterPanel->GetClass();
					const int32 PreviousRequest = Player->LastPrivateCharacterRequestId;
					const int32 PendingRequest = ++Player->LastPrivateCharacterRequestId;
					Player->PendingPrivateCharacterRequestId = PendingRequest;
					Player->PendingPrivateCharacterIndex = 0;
					CharacterPanel->ClosePanel();
					CharacterPanel = Cast<UASPrivateLobbyPanelWidget>(UI->OpenScreen(TEXT("PrivateCharacterSelection"), PanelClass, 40));
					if (TestNotNull(TEXT("Character window reopens while request is pending"), CharacterPanel))
					{
						Apply = Cast<UButton>(CharacterPanel->GetWidgetFromName(TEXT("ApplyButton")));
						CharacterPanel->SelectCharacter(0);
						Name = Cast<UTextBlock>(CharacterPanel->GetWidgetFromName(TEXT("CharacterNameText")));
						TestTrue(TEXT("Reopened window keeps selection locked while pending"), Name && Name->GetText().EqualTo(Expected->DisplayName));
						TestTrue(TEXT("Reopened window keeps apply disabled"), Apply && !Apply->GetIsEnabled());
						TestFalse(TEXT("Controller rejects a second request while pending"), Player->RequestPrivateCharacterChange(0));
						int32 Responses = 0;
						const auto ResponseHandle = Player->OnPrivateCharacterApplied.AddLambda([&Responses](int32, bool){ ++Responses; });
						Player->ClientPrivateCharacterApplied_Implementation(1, true, PreviousRequest);
						Player->ClientPrivateCharacterApplied_Implementation(1, true, PendingRequest);
						TestTrue(TEXT("Old or mismatched response cannot release pending request"), Player->IsPrivateCharacterChangePending());
						TestEqual(TEXT("Stale responses do not reach reopened UI"), Responses, 0);
						Player->ClientPrivateCharacterApplied_Implementation(0, false, PendingRequest);
						TestFalse(TEXT("Matching failure releases the request for retry"), Player->IsPrivateCharacterChangePending());
						TestEqual(TEXT("Only matching response is delivered"), Responses, 1);
						Player->ClientPrivateCharacterApplied_Implementation(0, false, PendingRequest);
						TestEqual(TEXT("Duplicate response is ignored"), Responses, 1);
						Player->OnPrivateCharacterApplied.Remove(ResponseHandle);
						CharacterPanel->SelectCharacter(0);
						TestTrue(TEXT("Selection and apply recover after response"), Apply && Apply->GetIsEnabled());
					}
				}
				TestFalse(TEXT("Private lobby skips the second character selection"), Mode->UsesMatchCharacterSelection());
				UI->CloseAllScreens();
				auto* State = Player->GetPlayerState<AASPlayerState>();
				auto* Abilities = Cast<UASAbilitySystemComponent>(State->GetAbilitySystemComponent());
				TestTrue(TEXT("Lobby blocks ability activation on the ASC"), Abilities->AreAbilityTagsBlocked(FGameplayTagContainer()));
				const FGameplayTag BlockedInputs[] = {ASGameplayTags::InputTag_Attack_Prepare, ASGameplayTags::InputTag_Attack_Primary,
					ASGameplayTags::InputTag_Dodge, ASGameplayTags::InputTag_Skill_Q, ASGameplayTags::InputTag_Skill_W,
					ASGameplayTags::InputTag_Skill_E, ASGameplayTags::InputTag_Skill_R};
				for (const FGameplayTag& Tag : BlockedInputs) Abilities->AbilityInputTagPressed(Tag);
				TestFalse(TEXT("Attack and skill input cannot enter targeting"), Abilities->HasMatchingGameplayTag(ASGameplayTags::State_Targeting));
				for (const auto& Spec : Abilities->GetActivatableAbilities())
					if (Cast<UASGameplayAbility_CharacterPrimaryAttack>(Spec.Ability))
						TestFalse(TEXT("Direct attack activation is blocked too"), Abilities->TryActivateAbility(Spec.Handle));
				World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
				TestFalse(TEXT("Lobby block does not apply in gameplay worlds"), Abilities->AreAbilityTagsBlocked(FGameplayTagContainer()));
				World->GetWorldSettings()->DefaultGameMode = ModeClass;
				auto* Quests = State->FindComponentByClass<UASQuestComponent>();
				TestFalse(TEXT("Invalid character indices are rejected"), Mode->ChangeCharacter(Player, 9999));
				const auto* Roster = Mode->GetCharacterRoster();
				if (Roster && Roster->Characters.Num() > 1)
				{
					const FVector Position = Pawn->GetActorLocation();
					TestTrue(TEXT("Character can change in current world"), Mode->ChangeCharacter(Player, 1));
					TestTrue(TEXT("New character preserves position"), Player->GetPawn()->GetActorLocation().Equals(Position, 1));
					TestEqual(TEXT("Character swap preserves quest component"), State->FindComponentByClass<UASQuestComponent>(), Quests);
					TestFalse(TEXT("Hub does not activate run module effects"), State->GetModuleComponent()->AreEffectsApplied());
					TestEqual(TEXT("Character swap does not queue travel"), World->NextURL, TravelBefore);
				}
			}
		}
	}
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASPrivateLobbyMovementTest, "ApocalypseSurvival.Lobby.AuthoredMapSupportsMovement",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASPrivateLobbyMovementTest::RunTest(const FString& Parameters)
{
	// Run in -game on the authored map so physics, navigation and input use normal engine startup.
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.World() && Context.WorldType == EWorldType::Game
			&& AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())) { World = Context.World(); break; }
	if (TestNotNull(TEXT("Run this gameplay test on PrivateLobby_Proto"), World))
	{
		auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		auto* Player = Cast<AASLobbyPlayerController>(World->GetFirstPlayerController());
		if (TestNotNull(TEXT("Lobby navigation system exists"), Nav) && TestNotNull(TEXT("Lobby player exists"), Player))
		{
			Nav->Build();
			for (ANavigationData* Data : Nav->NavDataSet) if (Data) Data->EnsureBuildCompletion();
			FNavLocation Destination;
			const bool bReachable = Nav->ProjectPointToNavigation(FVector(600, 0, 0), Destination, FVector(100, 100, 200));
			TestTrue(TEXT("Lobby floor contains walkable navigation"), bReachable);
			if (Player->GetPawn() && bReachable)
			{
				for (int32 Frame = 0; Frame < 30; ++Frame) { ++GFrameCounter; World->Tick(LEVELTICK_All, 1.f / 60); }
				const FVector Start = Player->GetPawn()->GetActorLocation();
				Player->RequestMoveTo(Destination.Location);
				for (int32 Frame = 0; Frame < 180; ++Frame) { ++GFrameCounter; World->Tick(LEVELTICK_All, 1.f / 60); }
				TestTrue(TEXT("Move request actually moves the lobby character"), FVector::Dist2D(Start, Player->GetPawn()->GetActorLocation()) > 200.f);
				TestTrue(TEXT("Character reaches destination"), FVector::Dist2D(Destination.Location, Player->GetPawn()->GetActorLocation()) < 120.f);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyCharacterPresentationTest, "ApocalypseSurvival.Lobby.CharacterPanelPresentation",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASLobbyCharacterPresentationTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.World() && Context.WorldType == EWorldType::Game
			&& AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())) { World = Context.World(); break; }
	if (!TestNotNull(TEXT("Game is running on the personal lobby map"), World)) return false;
	auto* Player = Cast<AASLobbyPlayerController>(World->GetFirstPlayerController());
	auto* Mode = World->GetAuthGameMode<AASPrivateLobbyGameMode>();
	if (!Player || !Mode) return false;
	Player->ClientOpenLobbyService(EASLobbyService::Characters, Mode->CharacterWidgetClass);
	if (FParse::Param(FCommandLine::Get(), TEXT("CaptureCharacterUI")))
	{
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([]()
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/PrivateLobbyCharacters.png"), true, false);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyDirectStartTest, "ApocalypseSurvival.Lobby.StartsWithLobbyCharacter",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASLobbyDirectStartTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.World() && Context.WorldType == EWorldType::Game
			&& AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())) { World = Context.World(); break; }
	if (!TestNotNull(TEXT("Game is running on the personal lobby map"), World)) return false;
	auto* Player = Cast<AASLobbyPlayerController>(World->GetFirstPlayerController());
	auto* Mode = World->GetAuthGameMode<AASPrivateLobbyGameMode>();
	if (!Player || !Mode) return false;
	TestTrue(TEXT("Lobby character changes before departure"), Mode->ChangeCharacter(Player, 1));
	const auto* Selected = Player->GetPlayerState<AASPlayerState>()->GetCharacterDefinition();
	Player->SetReady(true);
	Mode->TryStartGame(Player);
	TestTrue(TEXT("Start immediately enters travel, without selection phase"), World->GetGameState<AASLobbyGameState>()->LobbyPhase == EASLobbyPhase::Travelling);
	TestTrue(TEXT("Departure keeps the lobby character"), Player->GetPlayerState<AASPlayerState>()->GetCharacterDefinition() == Selected);
	TestTrue(TEXT("Selection is marked received before gameplay spawn"), Player->GetPlayerState<AASPlayerState>()->HasReceivedCharacterSelection());
	TestFalse(TEXT("Post-room character screen is never opened"), Player->GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>()->GetScreen(TEXT("CharacterSelection")) != nullptr);
	return true;
}
#endif
