#include "Core/UI/ViewModels/ASCharacterSelectViewModel.h"

#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Core/Framework/ASLobbyGameState.h"

void UASCharacterSelectViewModel::RefreshSelection(const int32 Index, const FASCharacterDisplayInfo& Info)
{
	SelectedCharacterInfo = Info;
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(SelectedCharacterInfo);
	UE_MVVM_SET_PROPERTY_VALUE(SelectedIndex, Index);
}

void UASCharacterSelectViewModel::RefreshNetwork(const AASLobbyGameState* State, const int32 LocalPlayerId,
	const float RemainingTime, const bool bRequestPending)
{
	const FASLobbyPlayerInfo* Local = State && LocalPlayerId != INDEX_NONE
		? State->LobbyPlayers.FindByPredicate([LocalPlayerId](const FASLobbyPlayerInfo& Player)
			{ return Player.PlayerId == LocalPlayerId; }) : nullptr;
	const bool bConfirmed = Local && Local->bCharacterReady;
	const FText NewTime = FText::AsNumber(FMath::Max(0, FMath::CeilToInt(RemainingTime)));
	if (!SelectionTimeText.EqualTo(NewTime)) UE_MVVM_SET_PROPERTY_VALUE(SelectionTimeText, NewTime);
	const FText NewConfirm = FText::FromString(bRequestPending ? TEXT("처리 중...")
		: bConfirmed ? TEXT("확정 취소") : TEXT("캐릭터 확정"));
	if (!ConfirmText.EqualTo(NewConfirm)) UE_MVVM_SET_PROPERTY_VALUE(ConfirmText, NewConfirm);
	const FText NewStatus = FText::FromString(bConfirmed
		? TEXT("확정 완료. 게임 이동 전까지 확정을 취소할 수 있습니다.")
		: TEXT("캐릭터를 선택하고 준비를 눌러 주세요."));
	if (!SelectionStatusText.EqualTo(NewStatus)) UE_MVVM_SET_PROPERTY_VALUE(SelectionStatusText, NewStatus);
	UE_MVVM_SET_PROPERTY_VALUE(bReadyEnabled, !bRequestPending && RemainingTime > 0.0f);
	UE_MVVM_SET_PROPERTY_VALUE(bSelectionEnabled, !bRequestPending && !bConfirmed && RemainingTime > 0.0f);
	FString List = TEXT("플레이어 선택 현황\n");
	if (State)
	{
		for (const FASLobbyPlayerInfo& Player : State->LobbyPlayers)
		{
			const UASCharacterDefinition* Definition = State->CharacterRoster
				? State->CharacterRoster->GetCharacterAt(Player.CharacterIndex) : nullptr;
			List += FString::Printf(TEXT("%s%s : %s · %s\n"), *Player.PlayerName,
				LocalPlayerId != INDEX_NONE && LocalPlayerId == Player.PlayerId ? TEXT(" (나)") : TEXT(""),
				Definition ? *Definition->DisplayName.ToString() : TEXT("선택 안 함"),
				Player.bCharacterReady ? TEXT("확정 완료") : TEXT("선택 중"));
		}
	}
	const FText NewList = FText::FromString(List);
	if (!PlayerListText.EqualTo(NewList)) UE_MVVM_SET_PROPERTY_VALUE(PlayerListText, NewList);
}
