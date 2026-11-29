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
	/** 저장된 경로와 같은 정의의 로스터 인덱스. 경로가 비었거나 로스터에 없으면 INDEX_NONE. 사용 가능 여부는 보지 않는다. */
	static int32 FindCharacterIndexByPath(const UASCharacterRoster* Roster, const FSoftObjectPath& Path);
	const UASCharacterRoster* GetCharacterRoster() const { return CharacterRoster.Get(); }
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
