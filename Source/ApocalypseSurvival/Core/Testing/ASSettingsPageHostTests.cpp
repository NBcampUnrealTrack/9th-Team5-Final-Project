#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ASSettingsPageHost.h"
#include "Core/UI/ASSettingsWidget.h"
#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Components/Button.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Slate/SGameLayerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASSettingsPageHostTest,
	"ApocalypseSurvival.UI.SettingsPage.SharedLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASSettingsPageHostTest::RunTest(const FString& Parameters)
{
	auto* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone(TEXT("SettingsPageTest"));
	auto* World = Instance->GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Viewport = NewObject<UGameViewportClient>(GEngine);
	Instance->GetWorldContext()->GameViewport = Viewport;
	Viewport->Init(*Instance->GetWorldContext(),Instance,false);
	Viewport->SetGameLayerManager(SNew(SGameLayerManager));
	FString Error;
	auto* Local = Instance->CreateLocalPlayer(0,Error,false);
	auto* Player = World->SpawnActor<APlayerController>();
	if (TestNotNull(TEXT("Local player"),Local))
	{
		Player->SetPlayer(Local);
		auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>();
		auto* Class = LoadClass<UASHubMainMenuWidget>(nullptr,TEXT("/Game/ApocalypseSurvival/Core/UI/FrontEnd/WBP_HubMainMenu.WBP_HubMainMenu_C"));
		auto* Menu = Class ? Cast<UASHubMainMenuWidget>(UI->OpenScreen(TEXT("MainMenu"),Class)) : nullptr;
		if (TestNotNull(TEXT("Authored main menu"),Menu))
		{
			auto* Pages = Cast<UWidgetSwitcher>(Menu->GetWidgetFromName(TEXT("MenuScreenSwitcher")));
			auto* Button = Cast<UButton>(Menu->GetWidgetFromName(TEXT("SettingsButton")));
			if (TestNotNull(TEXT("Settings action"),Button) && TestNotNull(TEXT("Authored pages"),Pages))
			{
				Button->OnClicked.Broadcast();
				auto* Settings = Cast<UASSettingsWidget>(Pages->GetActiveWidget());
				if (TestNotNull(TEXT("Main menu opens existing settings BP"),Settings))
				{
					Menu->CloseSettings();
					TestEqual(TEXT("Closing returns to the original main page"),Pages->GetActiveWidgetIndex(),0);
					Menu->OpenSettings();
					TestEqual(TEXT("Reopening reuses the settings page"),Pages->GetActiveWidget(),static_cast<UWidget*>(Settings));
					if (auto* Back = Cast<UButton>(Settings->GetWidgetFromName(TEXT("BackButton"))))
					{
						Back->OnClicked.Broadcast();
						TestEqual(TEXT("Authored back button uses the shared return path"),Pages->GetActiveWidgetIndex(),0);
					}
					else AddError(TEXT("Settings back button missing"));
					TestEqual(TEXT("Settings navigation retains the main menu screen"),UI->GetScreen(TEXT("MainMenu")),static_cast<UUserWidget*>(Menu));
					UI->CloseAllScreens(false);
					TestNull(TEXT("Teardown unbinds settings callback"),Settings->OnBackRequested.GetUObject());
				}
			}
		}
		UI->CloseAllScreens(false);
	}
	Instance->Shutdown(); GEngine->DestroyWorldContext(World); World->DestroyWorld(false);
	return true;
}
#endif
