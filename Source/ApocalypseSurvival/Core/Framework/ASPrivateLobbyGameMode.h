#pragma once

#include "CoreMinimal.h"
#include "Core/Framework/ASLobbyGameMode.h"
#include "ASPrivateLobbyGameMode.generated.h"

class UASCharacterRoster;
class UASCharacterDefinition;
class UUserWidget;

/** Local personal hub. Online waiting rooms retain their separate session rules. */
UCLASS()
class APOCALYPSESURVIVAL_API AASPrivateLobbyGameMode : public AASLobbyGameMode
{
	GENERATED_BODY()
public:
	AASPrivateLobbyGameMode();
	static bool IsPrivateLobby(const UWorld* World);
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual void HandleSeamlessTravelPlayer(AController*& Player) override;
	const UASCharacterRoster* GetCharacterRoster() const { return CharacterRoster.Get(); }

	/** 방 상태에 맞춰 모든 플레이어 폰의 공개 범위를 갱신한다. 방이 열린 뒤에는 모두에게 보이고, 아니면 소유자에게만 보인다. */
	void RefreshPawnVisibility();

	UFUNCTION(BlueprintCallable, Category = "PrivateLobby")
	bool ChangeCharacter(APlayerController* Player, int32 CharacterIndex);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PrivateLobby|UI")
	TSubclassOf<UUserWidget> MatchmakingWidgetClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "PrivateLobby|UI")
	TSubclassOf<UUserWidget> CharacterWidgetClass;

private:
	void ApplyPawnVisibility(APawn* Pawn);
};
