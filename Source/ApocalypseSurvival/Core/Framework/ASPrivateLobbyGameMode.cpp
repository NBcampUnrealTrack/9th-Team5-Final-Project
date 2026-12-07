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
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/PlayerStartPIE.h"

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

AActor* AASPrivateLobbyGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	// Pawns ignore each other's collision, so the engine would stack everyone on one start. Give each player their own.
	TArray<APlayerStart*> Starts;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		if (!It->IsA<APlayerStartPIE>()) Starts.Add(*It);
	if (Starts.IsEmpty()) return Super::ChoosePlayerStart_Implementation(Player);
	Starts.Sort([](const APlayerStart& A, const APlayerStart& B) { return A.GetName() < B.GetName(); });
	const int32 FirstIndex = Player && Player->PlayerState ? FMath::Max(0, Player->PlayerState->GetPlayerId()) % Starts.Num() : 0;
	for (int32 Offset = 0; Offset < Starts.Num(); ++Offset)
	{
		APlayerStart* Start = Starts[(FirstIndex + Offset) % Starts.Num()];
		bool bTaken = false;
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It && !bTaken; ++It)
		{
			const APawn* Other = It->Get() != Player ? It->Get()->GetPawn() : nullptr;
			bTaken = Other && FVector::DistSquared2D(Other->GetActorLocation(), Start->GetActorLocation()) < FMath::Square(SpawnSpacing);
		}
		if (!bTaken) return Start;
	}
	return Starts[FirstIndex];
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
	if (Definition && !Definition->IsSelectable()) Definition = nullptr;
	if (!Definition && InController && InController->IsLocalController()) Definition = Selection->GetSelectedCharacter();
	if (Definition && !Definition->IsSelectable()) Definition = nullptr;
	if (!Definition && InController && InController->IsLocalController())
	{
		const APlayerController* LocalController = Cast<APlayerController>(InController);
		const ULocalPlayer* Local = LocalController ? LocalController->GetLocalPlayer() : nullptr;
		const UASLocalSettingsSubsystem* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
		const int32 PreferredIndex = AASLobbyGameMode::FindCharacterIndexByPath(CharacterRoster,
			Settings ? Settings->GetLastSelectedCharacter() : FSoftObjectPath());
		if (CharacterRoster) Definition = CharacterRoster->GetSelectableCharacterAt(PreferredIndex);
	}
	if (!Definition && CharacterRoster)
	{
		Definition = CharacterRoster->GetSelectableCharacterAt(ResolveCharacterIndex(CharacterRoster, INDEX_NONE));
	}
	if (Definition)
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
	const UASCharacterDefinition* Definition = CharacterRoster ? CharacterRoster->GetSelectableCharacterAt(CharacterIndex) : nullptr;
	AASPlayerState* State = Player->GetPlayerState<AASPlayerState>();
	APawn* OldPawn = Player->GetPawn();
	if (!Definition || !State || !OldPawn) return false;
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
