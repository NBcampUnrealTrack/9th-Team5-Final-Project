#include "Core/UI/ViewModels/ASLobbyViewModel.h"

#include "Core/Framework/ASLobbyGameState.h"

void UASLobbyViewModel::Refresh(const AASLobbyGameState* State, const bool bIsLocalHost)
{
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
	const FText NewStatusText = FText::FromString(State && State->bGameStarting ? TEXT("게임으로 이동 중입니다.")
		: State && State->bCanStartGame ? TEXT("전원 준비 완료. 방장이 게임을 시작할 수 있습니다.")
		: TEXT("참가 인원과 전원의 준비 완료를 기다리고 있습니다."));
	if (!LobbyStatusText.EqualTo(NewStatusText)) UE_MVVM_SET_PROPERTY_VALUE(LobbyStatusText, NewStatusText);
	UE_MVVM_SET_PROPERTY_VALUE(bReadyEnabled, State && !State->bGameStarting);
	UE_MVVM_SET_PROPERTY_VALUE(bStartEnabled, State && bIsLocalHost && State->bCanStartGame);
	UE_MVVM_SET_PROPERTY_VALUE(bHost, bIsLocalHost);
	UE_MVVM_SET_PROPERTY_VALUE(StartVisibility, bIsLocalHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}
