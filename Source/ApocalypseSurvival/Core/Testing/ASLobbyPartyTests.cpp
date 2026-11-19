#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/UI/ASLobbyPartyHUDWidget.h"
#include "Core/UI/ASInGameMenuWidget.h"
#include "Core/UI/ASPlayerAvatarSubsystem.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Core/UI/ViewModels/ASLobbyViewModel.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Slate/SGameLayerManager.h"
#include "Components/Button.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyPartyModelTest,
	"ApocalypseSurvival.UI.Party.RoomStateAndAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASLobbyPartyModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* State = World->SpawnActor<AASLobbyGameState>();
	auto* Local = World->SpawnActor<APlayerState>(); Local->SetPlayerId(10);
	auto* Model = NewObject<UASLobbyPartyViewModel>();
	Model->Refresh(nullptr, Local, false, true);
	TestFalse(TEXT("No room cannot ready"), Model->Presentation.bReadyEnabled);
	TestFalse(TEXT("No room cannot start"), Model->Presentation.bShowStart);
	FASLobbyPlayerInfo Host; Host.PlayerId = 10; Host.PlayerName = TEXT("Host"); Host.bIsHost = true;
	FASLobbyPlayerInfo Guest; Guest.PlayerId = 20; Guest.PlayerName = TEXT("Guest");
	State->UpdateLobby({Guest, Host}, false, false);
	Model->Refresh(State, Local, true, true);
	if (TestEqual(TEXT("All current room members appear"), Model->Presentation.Members.Num(), 2))
	{
		TestTrue(TEXT("Host sorts first"), Model->Presentation.Members[0].bHost);
		TestTrue(TEXT("Local badge follows player ID"), Model->Presentation.Members[0].bLocal);
		TestTrue(TEXT("Guest has portrait fallback when Steam ID is absent"), Model->Presentation.Members[1].Picture == nullptr);
	}
	TestTrue(TEXT("Host can prepare"), Model->Presentation.bReadyEnabled);
	TestTrue(TEXT("Only host sees start control"), Model->Presentation.bShowStart);
	TestFalse(TEXT("Not everyone ready blocks start"), Model->Presentation.bStartEnabled);
	Model->Refresh(State, Local, true, false);
	TestFalse(TEXT("Module sync must complete before readiness"), Model->Presentation.bReadyEnabled);
	Host.bIsReady = Guest.bIsReady = true;
	State->UpdateLobby({Host, Guest}, true, false);
	Model->Refresh(State, Local, true, true);
	TestTrue(TEXT("All-ready host can start"), Model->Presentation.bStartEnabled);
	TestTrue(TEXT("Host ready check reflects server state"), Model->Presentation.bLocalReady);
	Model->Refresh(State, Local, true, false);
	TestTrue(TEXT("Ready cancellation remains available during resync"), Model->Presentation.bReadyEnabled);
	TestFalse(TEXT("Resync blocks starting"), Model->Presentation.bStartEnabled);
	Local->SetPlayerId(20);
	Model->Refresh(State, Local, true, true);
	TestFalse(TEXT("Guest never sees host-only start"), Model->Presentation.bShowStart);
	TestFalse(TEXT("Guest cannot start"), Model->Presentation.bStartEnabled);
	TestTrue(TEXT("Guest can change own readiness"), Model->Presentation.bReadyEnabled);
	State->UpdateLobby({Guest}, false, false);
	Model->Refresh(State, Local, true, true);
	TestEqual(TEXT("Departed member disappears"), Model->Presentation.Members.Num(), 1);
	State->MarkTravelling();
	Model->Refresh(State, Local, true, true);
	TestFalse(TEXT("Travelling blocks readiness"), Model->Presentation.bReadyEnabled);
	TestFalse(TEXT("Travelling blocks start"), Model->Presentation.bStartEnabled);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyPresentationAgreementTest,
	"ApocalypseSurvival.UI.Party.FullAndCompactShareActionPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASLobbyPresentationAgreementTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* State = World->SpawnActor<AASLobbyGameState>();
	auto* Local = World->SpawnActor<APlayerState>();
	auto* Full = NewObject<UASLobbyViewModel>();
	auto* Compact = NewObject<UASLobbyPartyViewModel>();
	FASLobbyPlayerInfo Host; Host.PlayerId = 10; Host.bIsHost = true;
	FASLobbyPlayerInfo Guest; Guest.PlayerId = 20;
	for (bool bReady : {false, true})
	for (bool bInRoom : {false, true})
	for (bool bProfileReady : {false, true})
	for (int32 LocalId : {10, 20, 99})
	for (auto Phase : {EASLobbyPhase::Waiting, EASLobbyPhase::CharacterSelection, EASLobbyPhase::Travelling})
	{
		Host.bIsReady = Guest.bIsReady = bReady;
		State->UpdateLobby({Host,Guest}, bReady, Phase == EASLobbyPhase::Travelling);
		State->LobbyPhase = Phase;
		Local->SetPlayerId(LocalId);
		Full->Refresh(State, Local, bInRoom, bProfileReady);
		Compact->Refresh(State, Local, bInRoom, bProfileReady);
		TestEqual(TEXT("Same readiness availability"), Full->IsReadyEnabled(), Compact->Presentation.bReadyEnabled);
		TestEqual(TEXT("Same host start availability"), Full->IsStartEnabled(), Compact->Presentation.bStartEnabled);
		TestEqual(TEXT("Same host-only visibility"), Full->IsHost(), Compact->Presentation.bShowStart);
		TestTrue(TEXT("Same status message"), Full->GetLobbyStatusText().EqualTo(Compact->Presentation.Status));
	}
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyPartyHUDTest,
	"ApocalypseSurvival.UI.Party.PersistsAfterMatchmakingCloses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASLobbyPartyHUDTest::RunTest(const FString& Parameters)
{
	auto* Online = IOnlineSubsystem::Get(FName(TEXT("NULL")));
	const IOnlineSessionPtr Interface = Online ? Online->GetSessionInterface() : nullptr;
	if (!TestTrue(TEXT("Local test session backend"), Interface.IsValid())) return false;
	if (!TestNull(TEXT("Do not replace an existing session"), Interface->GetNamedSession(NAME_GameSession))) return false;
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(TEXT("PartyHUDTest"));
	auto* Sessions = Instance->GetSubsystem<UASSessionSubsystem>();
	const auto OriginalInterface = Sessions->SessionInterface;
	Sessions->SessionInterface = Interface;
	UWorld* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	World->GetWorldSettings()->DefaultGameMode = AASPrivateLobbyGameMode::StaticClass();
	auto* State = World->SpawnActor<AASLobbyGameState>(); World->SetGameState(State);
	FASLobbyPlayerInfo Info; Info.PlayerId = 10; Info.PlayerName = TEXT("Player"); Info.bIsHost = true;
	State->UpdateLobby({Info}, false, false);
	auto* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	auto* Player = World->SpawnActor<AASLobbyPlayerController>();
	if (TestNotNull(TEXT("Local player"), Local))
	{
		Player->SetPlayer(Local);
		Player->PlayerState = World->SpawnActor<APlayerState>(); Player->PlayerState->SetPlayerId(10);
		auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
		UClass* Class = LoadClass<UASLobbyPartyHUDWidget>(nullptr, TEXT("/Game/ApocalypseSurvival/Core/UI/PrivateLobby/WBP_LobbyPartyHUD.WBP_LobbyPartyHUD_C"));
		if (TestNotNull(TEXT("Designer party HUD class"), Class))
		{
			auto* HUD = Cast<UASLobbyPartyHUDWidget>(UI->OpenHUD(TEXT("LobbyParty"), Class, 10));
			if (TestNotNull(TEXT("Party HUD opens"), HUD))
			{
				TestFalse(TEXT("Party HUD does not block gameplay as a modal"), UI->HasOpenScreens());
				TestEqual(TEXT("No room keeps the party panel hidden"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				TestNotNull(TEXT("Ready button is authored"), HUD->GetWidgetFromName(TEXT("ReadyButton")));
				TestNotNull(TEXT("Host start button is authored"), HUD->GetWidgetFromName(TEXT("StartGameButton")));
				TestNull(TEXT("No separate matchmaking button"), HUD->GetWidgetFromName(TEXT("MatchmakingButton")));
				auto* Expand = Cast<UButton>(HUD->GetWidgetFromName(TEXT("ExpandPartyButton")));
				TestNotNull(TEXT("Party list is clickable"), Expand);
				UI->OpenScreen(TEXT("Matchmaking"), UASInGameMenuWidget::StaticClass(), 40);
				Player->CloseMatchmaking();
				TestEqual(TEXT("Closing the browser without a room stays hidden"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				FOnlineSessionSettings Settings; Settings.NumPublicConnections = 2; Settings.bShouldAdvertise = false;
				TestTrue(TEXT("Create local room fixture"), Interface->CreateSession(0, NAME_GameSession, Settings));
				Sessions->OnSessionCreated.Broadcast(true); HUD->RefreshParty();
				TestEqual(TEXT("Joining a room alone does not show compact UI"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				Player->CloseMatchmaking();
				TestEqual(TEXT("Closing an absent window does not minimize"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				UI->OpenScreen(TEXT("Matchmaking"), UASInGameMenuWidget::StaticClass(), 40);
				HUD->RefreshParty();
				TestEqual(TEXT("Modal window hides compact panel"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				Player->CloseMatchmaking();
				TestEqual(TEXT("Closing matchmaking retains the same party HUD"), UI->GetHUD(TEXT("LobbyParty")), static_cast<UUserWidget*>(HUD));
				TestEqual(TEXT("Party HUD returns after matchmaking closes"), HUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
				if (Expand)
				{
					Expand->OnClicked.Broadcast();
					TestNotNull(TEXT("Clicking party area opens the original matchmaking window"), UI->GetScreen(TEXT("Matchmaking")));
					TestEqual(TEXT("Expanded matchmaking hides compact UI immediately"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
					Player->CloseMatchmaking();
					TestEqual(TEXT("Closing expanded matchmaking restores compact UI"), HUD->GetVisibility(), ESlateVisibility::SelfHitTestInvisible);
				}
				Sessions->OnSessionJoined.Broadcast(true, TEXT(""));
				TestEqual(TEXT("Joining another room resets minimized state"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				UI->OpenScreen(TEXT("Matchmaking"), UASInGameMenuWidget::StaticClass(), 40); Player->CloseMatchmaking();
				Interface->RemoveNamedSession(NAME_GameSession); HUD->RefreshParty();
				TestEqual(TEXT("Leaving the room hides compact UI"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				TestTrue(TEXT("Create next room fixture"), Interface->CreateSession(0, NAME_GameSession, Settings));
				Sessions->OnSessionCreated.Broadcast(true); HUD->RefreshParty();
				TestEqual(TEXT("A new room waits for matchmaking to close again"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				UI->OpenScreen(TEXT("Matchmaking"), UASInGameMenuWidget::StaticClass(), 40); Player->CloseMatchmaking();
				State->MarkTravelling(); HUD->RefreshParty();
				TestEqual(TEXT("Travel hides hub-only party controls"), HUD->GetVisibility(), ESlateVisibility::Collapsed);
				UI->CloseHUD(TEXT("LobbyParty"));
				TestFalse(TEXT("HUD cleanup removes it"), HUD->IsInViewport());
			}
		}
		TestNull(TEXT("Missing Steam profile safely uses fallback"), Instance->GetSubsystem<UASPlayerAvatarSubsystem>()->GetProfilePicture(Player->PlayerState));
	}
	Interface->RemoveNamedSession(NAME_GameSession);
	Sessions->SessionInterface = OriginalInterface;
	Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}

#endif
