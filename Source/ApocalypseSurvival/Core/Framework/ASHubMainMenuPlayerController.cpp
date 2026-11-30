#include "Core/Framework/ASHubMainMenuPlayerController.h"
#include "Core/Audio/ASSoundSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Sound/SoundBase.h"

AASHubMainMenuPlayerController::AASHubMainMenuPlayerController()
{
	bShowMouseCursor = true;
	MenuWidgetClass = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Core/UI/FrontEnd/WBP_HubMainMenu.WBP_HubMainMenu_C"));
}

void AASHubMainMenuPlayerController::BeginPlay() { Super::BeginPlay(); ShowMainMenu(); }
void AASHubMainMenuPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	if (HasActorBegunPlay()) ShowMainMenu();
}

void AASHubMainMenuPlayerController::ShowMainMenu()
{
	if (!IsLocalController()) return;
	ULocalPlayer* Local = GetLocalPlayer();
	auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI) return;
	const auto Class = MenuWidgetClass.LoadSynchronous();
	if (!Class || !UI->OpenScreen(TEXT("HubMainMenu"), Class) || bMainMenuMusicStarted) return;

	if (auto* Audio = UGameInstance::GetSubsystem<UASSoundSubsystem>(GetGameInstance()))
	{
		if (USoundBase* Music = GetDefault<UASFrontendSettings>()->MainMenuMusic.LoadSynchronous())
		{
			Audio->PlayMusic(Music);
			bMainMenuMusicStarted = true;
		}
	}
}

void AASHubMainMenuPlayerController::CloseMainMenu()
{
	if (bMainMenuMusicStarted)
	{
		bMainMenuMusicStarted = false;
		if (auto* Audio = UGameInstance::GetSubsystem<UASSoundSubsystem>(GetGameInstance())) Audio->StopMusic();
	}
	if (ULocalPlayer* Local = GetLocalPlayer())
		if (auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>())
			if (const auto* Window = UI->GetScreen(TEXT("HubMainMenu")); Window && Window->GetOwningPlayer() == this)
				UI->CloseScreen(TEXT("HubMainMenu"), false);
}

void AASHubMainMenuPlayerController::PreClientTravel(const FString& PendingURL, ETravelType Type, bool bSeamless)
{
	CloseMainMenu();
	Super::PreClientTravel(PendingURL, Type, bSeamless);
}

void AASHubMainMenuPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseMainMenu();
	Super::EndPlay(Reason);
}
