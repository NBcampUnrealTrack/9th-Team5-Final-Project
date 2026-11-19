#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"

#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/UI/ASPlayerAvatarSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"

bool FASLobbyPartyMember::operator==(const FASLobbyPartyMember& Other) const
{
	return PlayerId == Other.PlayerId && Name.EqualTo(Other.Name) && bHost == Other.bHost && bLocal == Other.bLocal && bReady == Other.bReady && Picture == Other.Picture;
}
bool FASLobbyPartyPresentation::operator==(const FASLobbyPartyPresentation& Other) const
{
	return Members == Other.Members && Title.EqualTo(Other.Title) && Status.EqualTo(Other.Status) && ReadyLabel.EqualTo(Other.ReadyLabel)
		&& bReadyEnabled == Other.bReadyEnabled && bStartEnabled == Other.bStartEnabled && bShowStart == Other.bShowStart && bLocalReady == Other.bLocalReady;
}

void UASLobbyPartyViewModel::Refresh(const AASLobbyGameState* State, const APlayerState* LocalPlayer, bool bInRoom, bool bProfileReady)
{
	FASLobbyPartyPresentation Value;
	const bool bWaiting = State && !State->bGameStarting && State->LobbyPhase == EASLobbyPhase::Waiting;
	const int32 LocalId = LocalPlayer ? LocalPlayer->GetPlayerId() : INDEX_NONE;
	UGameInstance* Instance = State && State->GetWorld() ? State->GetWorld()->GetGameInstance() : nullptr;
	UASPlayerAvatarSubsystem* Avatars = Instance ? Instance->GetSubsystem<UASPlayerAvatarSubsystem>() : nullptr;
	bool bLocalPresent = false, bLocalHost = false;
	if (State) for (const FASLobbyPlayerInfo& Info : State->LobbyPlayers)
	{
		FASLobbyPartyMember& Member = Value.Members.AddDefaulted_GetRef();
		Member.PlayerId = Info.PlayerId;
		Member.Name = FText::FromString(Info.PlayerName);
		Member.bHost = Info.bIsHost;
		Member.bReady = Info.bIsReady;
		Member.bLocal = LocalPlayer && Info.PlayerId == LocalId;
		if (Member.bLocal) { bLocalPresent = true; bLocalHost = Info.bIsHost; Value.bLocalReady = Info.bIsReady; }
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
	Value.bShowStart = bInRoom && bLocalPresent && bLocalHost;
	Value.bReadyEnabled = bInRoom && bWaiting && bLocalPresent && (Value.bLocalReady || bProfileReady);
	Value.bStartEnabled = Value.bShowStart && bWaiting && State->bCanStartGame && bProfileReady;
	Value.ReadyLabel = Value.bLocalReady ? NSLOCTEXT("PartyHUD", "CancelReady", "준비 취소") : NSLOCTEXT("PartyHUD", "Ready", "게임 준비");
	if (!bInRoom) Value.Status = NSLOCTEXT("PartyHUD", "NoRoom", "매칭창에서 방을 만들거나 참가하세요.");
	else if (!State || !bLocalPresent) Value.Status = NSLOCTEXT("PartyHUD", "Loading", "파티 정보를 불러오는 중입니다.");
	else if (!bWaiting) Value.Status = NSLOCTEXT("PartyHUD", "Starting", "출격을 준비하고 있습니다.");
	else if (!bProfileReady) Value.Status = NSLOCTEXT("PartyHUD", "Syncing", "모듈 적용을 기다리고 있습니다.");
	else if (State->bCanStartGame) Value.Status = bLocalHost ? NSLOCTEXT("PartyHUD", "CanStart", "전원 준비 완료. 출격할 수 있습니다.")
		: NSLOCTEXT("PartyHUD", "WaitHost", "전원 준비 완료. 방장의 시작을 기다립니다.");
	else Value.Status = NSLOCTEXT("PartyHUD", "WaitReady", "파티원의 준비를 기다리고 있습니다.");
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}
