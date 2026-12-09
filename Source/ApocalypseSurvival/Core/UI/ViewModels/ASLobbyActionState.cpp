#include "Core/UI/ViewModels/ASLobbyActionState.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "GameFramework/PlayerState.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Engine/GameInstance.h"

FASLobbyActionState FASLobbyActionState::Evaluate(const AASLobbyGameState* State, const APlayerState* LocalPlayer,
	bool bInRoom, bool bProfileReady)
{
	FASLobbyActionState Value;
	const FASLobbyPlayerInfo* Local = State && LocalPlayer ? State->LobbyPlayers.FindByPredicate(
		[LocalPlayer](const FASLobbyPlayerInfo& Info) { return Info.PlayerId == LocalPlayer->GetPlayerId(); }) : nullptr;
	const bool bWaiting = State && !State->bGameStarting && State->LobbyPhase == EASLobbyPhase::Waiting;
	Value.bHost = bInRoom && Local && Local->bIsHost;
	Value.bLocalReady = Local && Local->bIsReady;
	// 로비에서는 스킬 프리로드가 완료되거나 대기 시간이 지나면 준비/시작 가능
	const UGameInstance* GameInstance = LocalPlayer ? LocalPlayer->GetGameInstance() : nullptr;
	const UASLoadingFlowSubsystem* LoadingFlow = GameInstance ? GameInstance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
	const bool bGraphicsReady = !LoadingFlow || LoadingFlow->IsLobbyPreparationReady();
	Value.bReadyEnabled = bInRoom && bWaiting && Local && (Value.bLocalReady || (bProfileReady && bGraphicsReady));
	Value.bStartEnabled = Value.bHost && bWaiting && State->bCanStartGame && bProfileReady && bGraphicsReady;
	Value.ReadyLabel = Value.bLocalReady ? NSLOCTEXT("PartyHUD", "CancelReady", "준비 취소") : NSLOCTEXT("PartyHUD", "Ready", "게임 준비");
	if (!bInRoom) Value.Status = NSLOCTEXT("PartyHUD", "NoRoom", "매칭창에서 방을 만들거나 참가하세요.");
	else if (!State || !Local) Value.Status = NSLOCTEXT("PartyHUD", "Loading", "파티 정보를 불러오는 중입니다.");
	else if (!bWaiting) Value.Status = NSLOCTEXT("PartyHUD", "Starting", "출격을 준비하고 있습니다.");
	else if (!bProfileReady) Value.Status = NSLOCTEXT("PartyHUD", "Syncing", "모듈 적용을 기다리고 있습니다.");
	else if (!bGraphicsReady) Value.Status = NSLOCTEXT("PartyHUD", "PreparingGraphics", "그래픽을 준비하고 있습니다.");
	else if (State->bCanStartGame) Value.Status = Value.bHost ? NSLOCTEXT("PartyHUD", "CanStart", "전원 준비 완료. 출격할 수 있습니다.")
		: NSLOCTEXT("PartyHUD", "WaitHost", "전원 준비 완료. 방장의 시작을 기다립니다.");
	else Value.Status = NSLOCTEXT("PartyHUD", "WaitReady", "파티원의 준비를 기다리고 있습니다.");
	return Value;
}
