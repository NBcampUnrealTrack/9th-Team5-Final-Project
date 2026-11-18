#include "Core/UI/ASHubMainMenuWidget.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Engine/GameInstance.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"

UASHubMainMenuWidget::UASHubMainMenuWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	SetIsFocusable(true);
	PrivateLobbyMap = FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/Maps/PrivateLobby_Proto.PrivateLobby_Proto"));
}

void UASHubMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	bEnteringLobby = false;
	if (StartGameButton)
	{
		StartGameButton->SetIsEnabled(true);
		StartGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::HandleStartGame);
	}
	if (QuitGameButton) QuitGameButton->OnClicked.AddUniqueDynamic(this, &ThisClass::QuitGame);
	if (StatusText)
	{
		auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
		StatusText->SetText(Sessions ? Sessions->ReturnToMenuMessage : FText::GetEmpty());
		// Consume only after displaying it so it does not appear again in the matchmaking UI.
		if (Sessions) Sessions->ReturnToMenuMessage = FText::GetEmpty();
	}
}

void UASHubMainMenuWidget::NativeDestruct()
{
	if (StartGameButton) StartGameButton->OnClicked.RemoveDynamic(this, &ThisClass::HandleStartGame);
	if (QuitGameButton) QuitGameButton->OnClicked.RemoveDynamic(this, &ThisClass::QuitGame);
	Super::NativeDestruct();
}

void UASHubMainMenuWidget::HandleStartGame() { StartGame(); }

bool UASHubMainMenuWidget::StartGame()
{
	const APlayerController* Player = GetOwningPlayer();
	if (bEnteringLobby || !Player || !Player->IsLocalController()) return false;
	const FString Destination = PrivateLobbyMap.ToSoftObjectPath().GetLongPackageName();
	if (Destination.IsEmpty() || !FPackageName::DoesPackageExist(Destination))
	{
		if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "MissingLobby", "개인 로비 맵 설정을 확인해 주세요."));
		return false;
	}
	auto* Flow = GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>();
	if (!Flow || !Flow->TravelThroughLoadingLevel(Destination))
	{
		if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "LoadingFailed", "로비 로딩을 시작하지 못했습니다. 잠시 후 다시 시도해 주세요."));
		return false;
	}
	bEnteringLobby = true;
	if (StartGameButton) StartGameButton->SetIsEnabled(false);
	if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "EnteringLobby", "로비로 이동 중입니다."));
	// Stay offline while the shared loading level prepares the personal lobby.
	return true;
}

void UASHubMainMenuWidget::QuitGame()
{
	if (!bEnteringLobby) UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
