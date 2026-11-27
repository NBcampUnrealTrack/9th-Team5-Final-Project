#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ASLobbyGameMode.generated.h"

class UASCharacterRoster;
class AASLobbyPlayerController;

UCLASS()
class APOCALYPSESURVIVAL_API AASLobbyGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AASLobbyGameMode();
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void HandleSeamlessTravelPlayer(AController*& C) override;
	virtual void PostSeamlessTravel() override;
	virtual void Logout(AController* Exiting) override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	void RefreshLobby(AController* ExcludedPlayer = nullptr);
	void TryStartGame(APlayerController* RequestingPlayer);
	void SelectCharacter(AASLobbyPlayerController* Player, int32 Index);
	void SetCharacterReady(AASLobbyPlayerController* Player, bool bReady);
	static int32 ResolveCharacterIndex(const UASCharacterRoster* Roster, int32 RequestedIndex);
	bool UsesMatchCharacterSelection() const { return bUseMatchCharacterSelection; }

protected:
	/** Temporary switch: private hubs already choose a character before entering a room. */
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|CharacterSelect")
	bool bUseMatchCharacterSelection = true;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby", meta = (ClampMin = "1"))
	int32 MinimumPlayers = 2;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|CharacterSelect")
	TObjectPtr<const UASCharacterRoster> CharacterRoster;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|CharacterSelect", meta = (ClampMin = "1.0", Units = "s"))
	float CharacterSelectionDuration = 30.0f;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool bStartingGame = false;
	void FinishCharacterSelection(AController* ExcludedPlayer = nullptr);
	void AbortCharacterSelection(const FText& Message);
	void TryFinishCharacterSelection(AController* ExcludedPlayer = nullptr);
	FTimerHandle CharacterSelectionTimer;
};
