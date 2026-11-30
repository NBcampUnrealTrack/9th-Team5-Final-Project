#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "Core/UI/ViewModels/ASLobbyActionState.h"

#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/UI/ASPlayerAvatarSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformApplicationMisc.h"

bool FASLobbyPartyMember::operator==(const FASLobbyPartyMember& Other) const
{
	return PlayerId == Other.PlayerId && Name.EqualTo(Other.Name) && bHost == Other.bHost && bLocal == Other.bLocal && bReady == Other.bReady && Picture == Other.Picture;
}
bool FASLobbyPartyPresentation::operator==(const FASLobbyPartyPresentation& Other) const
{
	return Members == Other.Members && Title.EqualTo(Other.Title) && Status.EqualTo(Other.Status) && ReadyLabel.EqualTo(Other.ReadyLabel)
		&& RoomCode.EqualTo(Other.RoomCode) && InviteHint.EqualTo(Other.InviteHint) && bCanInvite == Other.bCanInvite
		&& bCanCopyRoomCode == Other.bCanCopyRoomCode && CopyFeedback.EqualTo(Other.CopyFeedback)
		&& bReadyEnabled == Other.bReadyEnabled && bStartEnabled == Other.bStartEnabled && bShowStart == Other.bShowStart && bLocalReady == Other.bLocalReady;
}

FString UASLobbyPartyViewModel::GetCopyableRoomCode(const AASLobbyGameState* State)
{
	return State && UASSessionSubsystem::IsValidRoomCode(State->RoomCode) ? State->RoomCode : FString();
}

void UASLobbyPartyViewModel::Refresh(const AASLobbyGameState* State, const APlayerState* LocalPlayer, bool bInRoom, bool bProfileReady)
{
	FASLobbyPartyPresentation Value;
	const auto Actions = FASLobbyActionState::Evaluate(State, LocalPlayer, bInRoom, bProfileReady);
	const int32 LocalId = LocalPlayer ? LocalPlayer->GetPlayerId() : INDEX_NONE;
	UGameInstance* Instance = State && State->GetWorld() ? State->GetWorld()->GetGameInstance() : nullptr;
	UASPlayerAvatarSubsystem* Avatars = Instance ? Instance->GetSubsystem<UASPlayerAvatarSubsystem>() : nullptr;
	const UASSessionSubsystem* Sessions = Instance ? Instance->GetSubsystem<UASSessionSubsystem>() : nullptr;
	if (State) for (const FASLobbyPlayerInfo& Info : State->LobbyPlayers)
	{
		FASLobbyPartyMember& Member = Value.Members.AddDefaulted_GetRef();
		Member.PlayerId = Info.PlayerId;
		Member.Name = FText::FromString(Info.PlayerName);
		Member.bHost = Info.bIsHost;
		Member.bReady = Info.bIsReady;
		Member.bLocal = LocalPlayer && Info.PlayerId == LocalId;
		const APlayerState* Player = Member.bLocal ? LocalPlayer : nullptr;
		for (const APlayerState* Candidate : State->PlayerArray)
			if (Candidate && Candidate->GetPlayerId() == Info.PlayerId) { Player = Candidate; break; }
		Member.Picture = Avatars ? Avatars->GetProfilePicture(Player) : nullptr;
		if (!Member.Picture)
			if (const auto* ASPlayer = Cast<AASPlayerState>(Player))
				if (const auto* Character = ASPlayer->GetCharacterDefinition()) Member.Picture = Character->Icon.LoadSynchronous();
	}
	Value.Members.StableSort([](const FASLobbyPartyMember& A, const FASLobbyPartyMember& B)
	{
		if (A.bHost != B.bHost) return A.bHost;
		return A.PlayerId < B.PlayerId;
	});
	Value.Title = FText::Format(NSLOCTEXT("PartyHUD", "Title", "파티  ·  {0}명"), FText::AsNumber(Value.Members.Num()));
	if (State && !State->RoomCode.IsEmpty())
		Value.RoomCode = FText::Format(NSLOCTEXT("Matchmaking", "LobbyRoomCode", "방 코드: {0}"), FText::FromString(State->RoomCode));
	Value.bCanCopyRoomCode = !GetCopyableRoomCode(State).IsEmpty();
	Value.CopyFeedback = CopyFeedbackText;
	Value.bCanInvite = State && !State->bGameStarting && Sessions && Sessions->CanInviteFriends();
	Value.InviteHint = Sessions && Sessions->IsSteamSession()
		? NSLOCTEXT("Matchmaking", "InviteHint", "Steam 오버레이에서 친구를 방으로 초대합니다. 방이 가득 찼거나 게임 시작 중에는 초대할 수 없습니다.")
		: NSLOCTEXT("Matchmaking", "InviteRequiresSteam", "Steam 로그인 상태로 실행해야 친구를 초대할 수 있습니다.");
	Value.bShowStart = Actions.bHost;
	Value.bReadyEnabled = Actions.bReadyEnabled;
	Value.bStartEnabled = Actions.bStartEnabled;
	Value.bLocalReady = Actions.bLocalReady;
	Value.ReadyLabel = Actions.ReadyLabel;
	Value.Status = InviteError.IsEmpty() ? Actions.Status : InviteError;
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}

void UASLobbyPartyViewModel::InviteFriends(UASSessionSubsystem* Sessions)
{
	if (Sessions && Sessions->ShowInviteFriendsUI()) return;
	InviteError = NSLOCTEXT("Matchmaking", "InviteFailed", "초대 창을 열지 못했습니다. Steam 로그인 및 게임 내 오버레이 설정을 확인해 주세요.");
	FASLobbyPartyPresentation Value = Presentation;
	Value.Status = InviteError;
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}

bool UASLobbyPartyViewModel::CopyRoomCode(const AASLobbyGameState* State)
{
	const FString Code = GetCopyableRoomCode(State);
	if (Code.IsEmpty()) return false;
	FPlatformApplicationMisc::ClipboardCopy(*Code);
	CopyFeedbackText = NSLOCTEXT("Matchmaking", "RoomCodeCopied", "방 코드를 복사했습니다");
	FASLobbyPartyPresentation Value = Presentation;
	Value.CopyFeedback = CopyFeedbackText;
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
	return true;
}

void UASLobbyPartyViewModel::ClearCopyFeedback()
{
	CopyFeedbackText = FText::GetEmpty();
	FASLobbyPartyPresentation Value = Presentation;
	Value.CopyFeedback = CopyFeedbackText;
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}
