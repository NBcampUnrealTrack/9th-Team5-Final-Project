#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "ASLobbyWidget.generated.h"

class UButton;
class UScrollBox;
class UTextBlock;
class UASLeaveRoomConfirmationWidget;
class UASLobbyPartyMemberWidget;
class UASLobbyPartyViewModel;
class UASLobbyViewModel;
class UASPlayerProfileComponent;

UCLASS()
class APOCALYPSESURVIVAL_API UASLobbyWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void ToggleReady();
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void RequestStartGame();
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void LeaveRoom();
	UFUNCTION(BlueprintCallable, Category = "Lobby|Steam")
	void InviteFriends();
	UFUNCTION(BlueprintPure, Category = "Lobby")
	AASLobbyGameState* GetLobbyState() const;
	UFUNCTION(BlueprintPure, Category = "Lobby")
	bool IsLocalHost() const;
	UFUNCTION(BlueprintCallable, Category = "Lobby")
	void CloseMatchmaking();

protected:
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Lobby|MVVM")
	TObjectPtr<UASLobbyViewModel> LobbyViewModel;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	UFUNCTION(BlueprintImplementableEvent, Category = "Lobby")
	void OnLobbyUpdated();
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ReadyButton;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UButton> StartGameButton;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UButton> LeaveRoomButton;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby|Steam", meta = (BindWidgetOptional))
	TObjectPtr<UButton> InviteFriendsButton;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UButton> CopyRoomCodeButton;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerListText;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LobbyStatusText;
	UPROPERTY(BlueprintReadOnly, Category = "Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RoomCodeText;

private:
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ReadyButtonLabel;
	void ConfirmLeaveRoom();
	UPROPERTY(Transient)
	TObjectPtr<UASLeaveRoomConfirmationWidget> LeaveConfirmation;
	UFUNCTION()
	void HandleLobbyUpdated();
	void HandleGameStateSet(AGameStateBase* State);
	UFUNCTION()
	void CopyRoomCode();
	void BindLocalProfile();
	void RefreshPlayerList();
	void ApplyPartyPresentation();
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UScrollBox> PlayerList;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|Appearance")
	TSubclassOf<UASLobbyPartyMemberWidget> PlayerRowClass;
	UPROPERTY(EditDefaultsOnly, Category = "Lobby|Appearance")
	FMargin PlayerRowPadding = FMargin(0.f, 0.f, 8.f, 10.f);
	UPROPERTY(Transient) TObjectPtr<UASLobbyPartyViewModel> PartyViewModel;
	FTimerHandle PlayerListRefreshTimer;
	FTimerHandle RoomCodeCopyFeedbackTimer;
	UPROPERTY(Transient) TObjectPtr<UASPlayerProfileComponent> BoundProfile;
	UPROPERTY(Transient)
	TObjectPtr<AASLobbyGameState> BoundState;
};
