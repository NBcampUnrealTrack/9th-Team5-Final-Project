#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Framework/ASCharacterSelectSubsystem.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "GameFramework/WorldSettings.h"
#include "Components/CapsuleComponent.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Modules/ASModuleComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

AASPrivateLobbyGameMode::AASPrivateLobbyGameMode()
{
	MinimumPlayers = 1;
	bUseMatchCharacterSelection = false;
	PlayerStateClass = AASPlayerState::StaticClass();
	PlayerControllerClass = AASLobbyPlayerController::StaticClass();
	CharacterRoster = GetDefault<UASFrontendSettings>()->CharacterRoster.LoadSynchronous();
	DefaultPawnClass = nullptr;
}

bool AASPrivateLobbyGameMode::IsPrivateLobby(const UWorld* World)
{
	const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
	return Settings && Settings->DefaultGameMode && Settings->DefaultGameMode->IsChildOf(StaticClass());
}

void AASPrivateLobbyGameMode::HandleSeamlessTravelPlayer(AController*& Player)
{
	// The UI-only lobby reset after Super. A playable hub must reset before spawning its avatar.
	if (auto* State = Player ? Player->GetPlayerState<AASPlayerState>() : nullptr)
	{
		const UASCharacterDefinition* Character = State->GetCharacterDefinition();
		State->ResetForNewMatch();
		State->SetCharacterDefinition(Character);
	}
	AGameModeBase::HandleSeamlessTravelPlayer(Player);
	RefreshLobby();
}

void AASPrivateLobbyGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	// A gameplay connection is allowed only after the owner explicitly creates a room.
	if (ErrorMessage.IsEmpty() && !GetGameInstance()->GetSubsystem<UASSessionSubsystem>()->HasActiveRoom())
		ErrorMessage = TEXT("This is a private lobby.");
}

void AASPrivateLobbyGameMode::RestartPlayer(AController* NewPlayer)
{
	Super::RestartPlayer(NewPlayer);
	APawn* Pawn = NewPlayer ? NewPlayer->GetPawn() : nullptr;
	if (!Pawn) return;
	ApplyPawnVisibility(Pawn);
}

void AASPrivateLobbyGameMode::ApplyPawnVisibility(APawn* Pawn)
{
	if (!Pawn) return;
	if (auto* Character = Cast<AASPlayerCharacter>(Pawn))
		Character->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	APlayerController* Local = GetWorld()->GetFirstPlayerController();
	const bool bOtherPlayersPawn = Local && Local->IsLocalController() && Pawn->GetController() != Local;
	// In an open room everyone shares one space. Alone, each player sees only their personal hub.
	const auto* Sessions = GetGameInstance()->GetSubsystem<UASSessionSubsystem>();
	const bool bShared = Sessions && Sessions->HasActiveRoom();
	Pawn->bOnlyRelevantToOwner = !bShared;
	if (!bOtherPlayersPawn) return;
	if (bShared) Local->HiddenActors.Remove(Pawn);
	else Local->HiddenActors.AddUnique(Pawn);
}

void AASPrivateLobbyGameMode::RefreshPawnVisibility()
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (const APlayerController* Player = It->Get()) ApplyPawnVisibility(Player->GetPawn());
}

UClass* AASPrivateLobbyGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
	UASCharacterSelectSubsystem* Selection = GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>();
	AASPlayerState* State = InController ? InController->GetPlayerState<AASPlayerState>() : nullptr;
	const UASCharacterDefinition* Definition = State ? State->GetCharacterDefinition() : nullptr;
	if (!Definition && InController && InController->IsLocalController()) Definition = Selection->GetSelectedCharacter();
	if (!Definition && InController && InController->IsLocalController())
	{
		const APlayerController* LocalController = Cast<APlayerController>(InController);
		const ULocalPlayer* Local = LocalController ? LocalController->GetLocalPlayer() : nullptr;
		const UASLocalSettingsSubsystem* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
		const int32 PreferredIndex = AASLobbyGameMode::FindCharacterIndexByPath(CharacterRoster,
			Settings ? Settings->GetLastSelectedCharacter() : FSoftObjectPath());
		const UASCharacterDefinition* Preferred = CharacterRoster ? CharacterRoster->GetCharacterAt(PreferredIndex) : nullptr;
		if (Preferred && Preferred->CharacterClass) Definition = Preferred;
	}
	if (!Definition || !Definition->CharacterClass)
	{
		if (CharacterRoster)
			for (int32 Index = 0; Index < CharacterRoster->Characters.Num(); ++Index)
			{
				const UASCharacterDefinition* Candidate = CharacterRoster->GetCharacterAt(Index);
				if (Candidate && Candidate->CharacterClass) { Definition = Candidate; break; }
			}
	}
	if (Definition && Definition->CharacterClass)
	{
		if (InController && InController->IsLocalController()) Selection->SetSelectedCharacter(Definition);
		if (State) State->SetCharacterDefinition(Definition);
		return Definition->CharacterClass;
	}
	UE_LOG(LogTemp, Error, TEXT("[PrivateLobby] Configure a roster containing a playable character."));
	return Super::GetDefaultPawnClassForController_Implementation(InController);
}

bool AASPrivateLobbyGameMode::ChangeCharacter(APlayerController* Player, const int32 CharacterIndex)
{
	if (!HasAuthority() || !Player) return false;
	if (const auto* State = GetGameState<AASLobbyGameState>(); State && State->bGameStarting) return false;
	const UASCharacterDefinition* Definition = CharacterRoster ? CharacterRoster->GetCharacterAt(CharacterIndex) : nullptr;
	AASPlayerState* State = Player->GetPlayerState<AASPlayerState>();
	APawn* OldPawn = Player->GetPawn();
	if (!Definition || !Definition->CharacterClass || !State || !OldPawn) return false;
	if (State->GetCharacterDefinition() == Definition) return true;
	// Spawn first, so a failed class spawn leaves the current character intact.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// Keep the new character's default scale instead of multiplying it by the previous pawn's scale.
	APawn* NewPawn = GetWorld()->SpawnActor<APawn>(Definition->CharacterClass,
		OldPawn->GetActorLocation(), OldPawn->GetActorRotation(), Params);
	if (!NewPawn) return false;
	UASModuleComponent* Modules = State->FindComponentByClass<UASModuleComponent>();
	const auto Loadout = Modules->GetEquippedModules();
	Player->UnPossess();
	OldPawn->Destroy();
	State->ResetForNewMatch();
	State->SetCharacterDefinition(Definition);
	FString Error;
	if (!Modules->ConfigureLoadout(Loadout, Error)) UE_LOG(LogTemp, Error, TEXT("[PrivateLobby] %s"), *Error);
	if (Player->IsLocalController()) GetGameInstance()->GetSubsystem<UASCharacterSelectSubsystem>()->SetSelectedCharacter(Definition);
	Player->Possess(NewPawn);
	ApplyPawnVisibility(NewPawn);
	if (auto* LobbyPlayer = Cast<AASLobbyPlayerController>(Player)) LobbyPlayer->InvalidateReadyForModuleChange();
	return true;
}
