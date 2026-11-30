#include "Core/Rewards/ASRunResultComponent.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASResultWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Net/UnrealNetwork.h"

UASRunResultComponent::UASRunResultComponent() { PrimaryComponentTick.bCanEverTick = false; SetIsReplicatedByDefault(true); }
void UASRunResultComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UASRunResultComponent, Result, COND_OwnerOnly);
}
void UASRunResultComponent::BeginPlay()
{
	Super::BeginPlay();
	GetWorld()->GameStateSetEvent.AddUObject(this, &ThisClass::BindGameState);
	BindGameState(GetWorld()->GetGameState());
}
void UASRunResultComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorld()->GameStateSetEvent.RemoveAll(this);
	if (BoundState.IsValid()) BoundState->OnPhaseChanged.RemoveDynamic(this, &ThisClass::HandlePhase);
	Super::EndPlay(Reason);
}
void UASRunResultComponent::BindGameState(AGameStateBase* State)
{
	if (BoundState.IsValid()) BoundState->OnPhaseChanged.RemoveDynamic(this, &ThisClass::HandlePhase);
	BoundState = Cast<AASGameState>(State);
	if (BoundState.IsValid()) BoundState->OnPhaseChanged.AddUniqueDynamic(this, &ThisClass::HandlePhase);
	TryPresentResult();
}
void UASRunResultComponent::SetRunResult(const FASRunResult& Snapshot)
{
	if (!GetOwner()->HasAuthority() || !Snapshot.RunId.IsValid() || Result.RunId.IsValid()) return;
	Result = Snapshot; bSaveAcknowledged = false;
	GetOwner()->ForceNetUpdate();
	ClientReceiveResult(Result);
}
void UASRunResultComponent::ClientReceiveResult_Implementation(const FASRunResult& Snapshot)
{
	Result = Snapshot;
	OnRep_Result();
}
void UASRunResultComponent::ResetForNewRun()
{
	if (!GetOwner()->HasAuthority()) return;
	Result = FASRunResult(); bSaveAcknowledged = false;
	LocalRunId.Invalidate(); bLocalSaved = false; LocalSaveError.Reset();
	GetOwner()->ForceNetUpdate();
}
/* Result notification is also used when a late connection receives the owner-only snapshot. */
void UASRunResultComponent::OnRep_Result()
{
	if (LocalRunId != Result.RunId) { LocalRunId = Result.RunId; bLocalSaved = false; LocalSaveError.Reset(); }
	RetrySaveRewards();
	TryPresentResult();
}
void UASRunResultComponent::RetrySaveRewards()
{
	const auto* State = Cast<APlayerState>(GetOwner());
	const auto* Player = State ? State->GetPlayerController() : nullptr;
	if (!Player || !Player->IsLocalController() || !Result.RunId.IsValid()) return;
	if (bLocalSaved) { ServerConfirmSaved(Result.RunId); return; }
	LocalSaveError = Result.RewardError;
	if (LocalSaveError.IsEmpty())
	{
		auto* Collection = UASModuleCollectionSubsystem::Get(Player);
		if (Result.Modules.IsEmpty()) bLocalSaved = true;
		else if (!Collection) LocalSaveError = TEXT("개인 모듈 보관함을 찾을 수 없습니다. 저장을 다시 시도해 주세요.");
		else bLocalSaved = Collection->GrantModuleInstances(Result.Modules, LocalSaveError);
		if (bLocalSaved) ServerConfirmSaved(Result.RunId);
	}
	OnResultChanged.Broadcast();
}
void UASRunResultComponent::ServerConfirmSaved_Implementation(FGuid Id)
{
	if (Id != Result.RunId || !Id.IsValid()) return;
	bSaveAcknowledged = true;
	if (const auto* State = GetWorld()->GetGameState<AASGameState>())
		if (auto* Rewards = State->FindComponentByClass<UASRunRewardComponent>()) Rewards->RefreshReturnReadiness();
}
void UASRunResultComponent::HandlePhase(EGamePhase Phase) { TryPresentResult(); }
void UASRunResultComponent::TryPresentResult()
{
	if (!Result.RunId.IsValid() || !BoundState.IsValid() || !BoundState->IsGameEnded()) return;
	const auto* State = Cast<APlayerState>(GetOwner());
	auto* Player = State ? State->GetPlayerController() : nullptr;
	const auto* Local = Player ? Player->GetLocalPlayer() : nullptr;
	auto* UI = Local ? Local->GetSubsystem<UASUIManagerSubsystem>() : nullptr;
	if (!UI || UI->GetScreen(TEXT("GameResult"))) return;
	// 사망 효과음 등 게임 효과음이 결과창 뒤에서 이어지지 않게 낮춘다.
	if (auto* LocalSettings = Local->GetSubsystem<UASLocalSettingsSubsystem>()) LocalSettings->SetResultAudioDucked(true);
	const auto* Settings = GetDefault<UASFrontendSettings>();
	if (auto* Widget = CreateWidget<UASResultWidget>(Player, Settings->ResultWidgetClass.LoadSynchronous()))
		UASUIManagerSubsystem::ShowResultScreen(Widget, Settings->ResultWindowZOrder);
}
