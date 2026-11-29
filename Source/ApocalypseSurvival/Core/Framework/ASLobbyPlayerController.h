#pragma once

#include "CoreMinimal.h"
#include "Core/Framework/ASPlayerController.h"
#include "Interaction/ASLobbyServiceNpc.h"
#include "ASLobbyPlayerController.generated.h"

class UUserWidget;
class UASCharacterSelectWidget;
class AASLobbyGameState;
class AGameStateBase;

DECLARE_MULTICAST_DELEGATE_TwoParams(FASPrivateCharacterApplied, int32, bool);

UCLASS()
class APOCALYPSESURVIVAL_API AASLobbyPlayerController : public AASPlayerController
{
	GENERATED_BODY()

public:
	AASLobbyPlayerController();
	UFUNCTION(BlueprintCallable, Category = "Lobby|UI")
	void OpenMatchmaking();
	UFUNCTION(BlueprintCallable, Category = "Lobby|UI")
	void CloseMatchmaking();
	UFUNCTION(Client, Reliable)
	void ClientOpenLobbyService(EASLobbyService Service, TSubclassOf<UUserWidget> WindowClass);
	bool RequestPrivateCharacterChange(int32 Index);
	bool IsPrivateCharacterChangePending() const { return PendingPrivateCharacterRequestId != 0; }
	FASPrivateCharacterApplied OnPrivateCharacterApplied;
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void SetReady(bool bReady);
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void StartLobbyGame();
	bool IsReady() const { return bReadyOnServer; }
	void InvalidateReadyForModuleChange();
	UFUNCTION(BlueprintCallable, Category = "CharacterSelect")
	void SelectLobbyCharacter(int32 Index);
	UFUNCTION(BlueprintCallable, Category = "CharacterSelect")
	void SetCharacterReady(bool bReady);
	int32 GetCharacterIndex() const { return CharacterIndexOnServer; }
	bool IsCharacterReady() const { return bCharacterReadyOnServer; }
	void InitializeCharacterSelection(int32 DefaultIndex);
	void SetCharacterSelectionOnServer(int32 Index, bool bReady);

protected:
	virtual void OnRep_Pawn() override;
	virtual void BeginPlay() override;
	virtual void ReceivedPlayer() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PreClientTravel(const FString& PendingURL, ETravelType TravelType, bool bIsSeamlessTravel) override;

	UPROPERTY(EditDefaultsOnly, Category = "Lobby|UI")
	TSubclassOf<UUserWidget> LobbyWidgetClass;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|UI")
	TSubclassOf<UASCharacterSelectWidget> CharacterSelectWidgetClass;

private:
	UFUNCTION(Server, Reliable)
	void ServerChangePrivateCharacter(int32 Index, int32 RequestId);
	UFUNCTION(Client, Reliable)
	void ClientPrivateCharacterApplied(int32 Index, bool bSuccess, int32 RequestId);
	int32 LastPrivateCharacterRequestId = 0;
	int32 PendingPrivateCharacterRequestId = 0;
	int32 PendingPrivateCharacterIndex = INDEX_NONE;
	bool bSubmittedPrivateCharacter = false;
	void ShowMatchmakingWindow(TSubclassOf<UUserWidget> ContentClass);
	void InitializeLobbyUI();
	UFUNCTION(Server, Reliable)
	void ServerSetReady(bool bReady);
	UFUNCTION(Server, Reliable)
	void ServerStartLobbyGame();
	UFUNCTION(Server, Reliable)
	void ServerSelectLobbyCharacter(int32 Index);
	UFUNCTION(Server, Reliable)
	void ServerSetPreferredCharacter(const FSoftObjectPath& Path);
	UFUNCTION(Server, Reliable)
	void ServerSetCharacterReady(bool bReady);
	UFUNCTION()
	void HandleLobbyPhaseChanged();
	void HandleGameStateSet(AGameStateBase* State);
	void RemoveOwnedWidgets(TSubclassOf<UUserWidget> WidgetClass);
	void ClearLobbyScreens();
	int32 CharacterIndexOnServer = INDEX_NONE;
	bool bCharacterReadyOnServer = false;
	FSoftObjectPath PreferredCharacterOnServer;
	bool bPlayerPickedCharacterOnServer = false;
	bool bSentPreferredCharacter = false;
	UPROPERTY(Transient)
	TObjectPtr<AASLobbyGameState> BoundLobbyState;
	UPROPERTY(Transient)
	TObjectPtr<UASCharacterSelectWidget> CharacterSelectWidget;
	bool bReadyOnServer = false;
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> LobbyWidget;
};
