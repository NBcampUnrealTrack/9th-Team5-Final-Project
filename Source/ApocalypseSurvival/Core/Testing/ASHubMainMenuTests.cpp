#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Core/Framework/ASHubMainMenuGameMode.h"
#include "Core/Framework/ASHubMainMenuPlayerController.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Components/Button.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Slate/SGameLayerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASHubMainMenuTest, "ApocalypseSurvival.Lobby.MainMenuStartEntersPersonalHub",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASHubMainMenuTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(FName(TEXT("HubMainMenuTest")));
	UWorld* World = Instance->GetWorld();
	World->GetWorldSettings()->DefaultGameMode = AASHubMainMenuGameMode::StaticClass();
	World->SetGameMode(FURL());
	World->InitializeActorsForPlay(FURL());
	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(), Instance, false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	FString Error;
	ULocalPlayer* Local = Instance->CreateLocalPlayer(0, Error, false);
	if (TestNotNull(TEXT("Local player"), Local) && TestTrue(TEXT("Menu controller spawns"), Local->SpawnPlayActor(TEXT(""), Error, World)))
	{
		World->GetWorldSettings()->NotifyBeginPlay();
		auto* Player = Cast<AASHubMainMenuPlayerController>(Local->PlayerController);
		if (TestNotNull(TEXT("New menu uses its own controller"), Player))
		{
			TestNull(TEXT("Menu does not spawn a gameplay character"), Player->GetPawn());
			auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
			auto* Menu = Cast<UASHubMainMenuWidget>(UI->GetScreen(TEXT("HubMainMenu")));
			if (TestNotNull(TEXT("New menu opens automatically"), Menu))
			{
				auto* Start = Cast<UButton>(Menu->GetWidgetFromName(TEXT("StartGameButton")));
				if (TestNotNull(TEXT("Designer game start button exists"), Start))
				{
					Start->OnClicked.Broadcast();
					TestTrue(TEXT("Clicking start queues personal lobby"), Instance->GetWorldContext()->TravelURL.Contains(TEXT("/Maps/PrivateLobby_Proto")));
					TestFalse(TEXT("Entering personal lobby does not request listen server"), Instance->GetWorldContext()->TravelURL.Contains(TEXT("listen")));
					TestFalse(TEXT("Start button is disabled while entering lobby"), Start->GetIsEnabled());
					TestFalse(TEXT("Repeated start is ignored"), Menu->StartGame());
					TestFalse(TEXT("Entering lobby does not create an online room"), Instance->GetSubsystem<UASSessionSubsystem>()->HasActiveRoom());
				}
			}
		}
	}
	Instance->GetWorldContext()->TravelURL.Reset();
	Instance->Shutdown();
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}
#endif
