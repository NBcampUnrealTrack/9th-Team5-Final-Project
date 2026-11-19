#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "Core/UI/ViewModels/ASLobbyActionState.h"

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
	const auto Actions = FASLobbyActionState::Evaluate(State, LocalPlayer, bInRoom, bProfileReady);
	const int32 LocalId = LocalPlayer ? LocalPlayer->GetPlayerId() : INDEX_NONE;
	UGameInstance* Instance = State && State->GetWorld() ? State->GetWorld()->GetGameInstance() : nullptr;
	UASPlayerAvatarSubsystem* Avatars = Instance ? Instance->GetSubsystem<UASPlayerAvatarSubsystem>() : nullptr;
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
	Value.bShowStart = Actions.bHost;
	Value.bReadyEnabled = Actions.bReadyEnabled;
	Value.bStartEnabled = Actions.bStartEnabled;
	Value.bLocalReady = Actions.bLocalReady;
	Value.ReadyLabel = Actions.ReadyLabel;
	Value.Status = Actions.Status;
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Value);
}
