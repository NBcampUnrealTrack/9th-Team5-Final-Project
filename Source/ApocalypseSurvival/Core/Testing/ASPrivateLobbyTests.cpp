#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Interaction/ASLobbyServiceNpc.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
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
				Npc->Interact_Implementation(Pawn);
				TestEqual(TEXT("Repeated interaction reuses the same window"), UI->GetScreen(TEXT("Matchmaking")), Window);
				TestEqual(TEXT("Opening matching does not queue travel"), World->NextURL, TravelBefore);
				TestTrue(TEXT("Opening matching preserves current pawn"), Player->GetPawn() == Pawn);
				Player->CloseMatchmaking();
				TestNull(TEXT("Closing window returns to hub"), UI->GetScreen(TEXT("Matchmaking")));
				Npc->Service = EASLobbyService::Characters;
				Npc->Interact_Implementation(Pawn);
				TestNotNull(TEXT("Character NPC opens character window"), UI->GetScreen(TEXT("PrivateCharacterSelection")));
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
#endif
