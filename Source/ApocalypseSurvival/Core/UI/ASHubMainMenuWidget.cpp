#include "Core/UI/ASHubMainMenuWidget.h"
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
	bEnteringLobby = true;
	if (StartGameButton) StartGameButton->SetIsEnabled(false);
	if (StatusText) StatusText->SetText(NSLOCTEXT("HubMainMenu", "EnteringLobby", "로비로 이동 중입니다."));
	// Enter the personal world offline. A room is created only at the matchmaking NPC.
	UGameplayStatics::OpenLevel(this, FName(*Destination), true);
	return true;
}

void UASHubMainMenuWidget::QuitGame()
{
	if (!bEnteringLobby) UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}
