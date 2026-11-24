#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "ASLobbyViewModel.generated.h"

class AASLobbyGameState;
class APlayerState;

// Local presentation of replicated lobby state. Ready/start requests still go to the server.
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASLobbyViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	void Refresh(const AASLobbyGameState* State, const APlayerState* LocalPlayer, bool bInRoom, bool bProfileReady);
	FText GetPlayerListText() const { return PlayerListText; }
	FText GetLobbyStatusText() const { return LobbyStatusText; }
	const FText& GetReadyLabel() const { return ReadyLabel; }
	bool IsReadyEnabled() const { return bReadyEnabled; }
	bool IsStartEnabled() const { return bStartEnabled; }
	bool IsHost() const { return bHost; }
	ESlateVisibility GetStartVisibility() const { return StartVisibility; }

private:
	FText ReadyLabel;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	FText PlayerListText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	FText LobbyStatusText;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	bool bReadyEnabled = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	bool bStartEnabled = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	bool bHost = false;
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Lobby", meta = (AllowPrivateAccess = "true"))
	ESlateVisibility StartVisibility = ESlateVisibility::Collapsed;
};
