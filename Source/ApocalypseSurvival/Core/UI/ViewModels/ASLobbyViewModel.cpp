#include "Core/UI/ViewModels/ASLobbyViewModel.h"

#include "Core/Framework/ASLobbyGameState.h"
#include "Core/UI/ViewModels/ASLobbyActionState.h"

void UASLobbyViewModel::Refresh(const AASLobbyGameState* State, const APlayerState* LocalPlayer, bool bInRoom, bool bProfileReady)
{
	const auto Actions = FASLobbyActionState::Evaluate(State, LocalPlayer, bInRoom, bProfileReady);
	ReadyLabel = Actions.ReadyLabel;
	FString List;
	if (State)
	{
		for (const FASLobbyPlayerInfo& Player : State->LobbyPlayers)
		{
			List += FString::Printf(TEXT("%s%s : %s\n"), *Player.PlayerName,
				Player.bIsHost ? TEXT(" (방장)") : TEXT(""), Player.bIsReady ? TEXT("준비 완료") : TEXT("준비 중"));
		}
	}
	const FText NewPlayerListText = FText::FromString(List);
	if (!PlayerListText.EqualTo(NewPlayerListText)) UE_MVVM_SET_PROPERTY_VALUE(PlayerListText, NewPlayerListText);
	if (!LobbyStatusText.EqualTo(Actions.Status)) UE_MVVM_SET_PROPERTY_VALUE(LobbyStatusText, Actions.Status);
	UE_MVVM_SET_PROPERTY_VALUE(bReadyEnabled, Actions.bReadyEnabled);
	UE_MVVM_SET_PROPERTY_VALUE(bStartEnabled, Actions.bStartEnabled);
	UE_MVVM_SET_PROPERTY_VALUE(bHost, Actions.bHost);
	UE_MVVM_SET_PROPERTY_VALUE(StartVisibility, Actions.bHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}
