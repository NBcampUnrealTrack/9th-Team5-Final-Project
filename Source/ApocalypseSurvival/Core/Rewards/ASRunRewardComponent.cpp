#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Rewards/ASRunRewardSettings.h"
#include "Core/Rewards/ASRunResultComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "Net/UnrealNetwork.h"
#include "Quests/ASQuestComponent.h"

UASRunRewardComponent::UASRunRewardComponent() { PrimaryComponentTick.bCanEverTick = false; SetIsReplicatedByDefault(true); }
void UASRunRewardComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UASRunRewardComponent, bReturnReady);
}
void UASRunRewardComponent::StartRun()
{
	if (!GetOwner()->HasAuthority() || bRunning || bFinalized) return;
	RunId = FGuid::NewGuid(); TeamScore = 0; StartTime = GetWorld()->GetTimeSeconds(); bRunning = true;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (const auto* Player = It->Get(); Player && Player->PlayerState)
			if (auto* Result = Player->PlayerState->FindComponentByClass<UASRunResultComponent>()) Result->ResetForNewRun();
}
void UASRunRewardComponent::ReportMonsterDefeated(UWorld* World, const UASMonsterDefinition* Definition, bool bScheduledBoss)
{
	const auto* State = World ? World->GetGameState<AASGameState>() : nullptr;
	auto* Rewards = State ? State->FindComponentByClass<UASRunRewardComponent>() : nullptr;
	if (!Rewards || !State->HasAuthority() || State->IsGameEnded() || !Rewards->bRunning || Rewards->bFinalized) return;
	const auto Tier = bScheduledBoss ? EASMonsterRewardTier::Boss : Definition ? Definition->RunRewardTier : EASMonsterRewardTier::Normal;
	const int64 Points = GetDefault<UASRunRewardSettings>()->GetKillScore(Tier);
	Rewards->TeamScore = FMath::Min(Rewards->TeamScore, MAX_int64 - Points) + Points;
}
void UASRunRewardComponent::FinishRun(bool bVictory, EASRunFailureReason FailureReason)
{
	if (!GetOwner()->HasAuthority() || bFinalized) return;
	if (!RunId.IsValid()) RunId = FGuid::NewGuid();
	const float Duration = bRunning ? FMath::Max(0.f, static_cast<float>(GetWorld()->GetTimeSeconds() - StartTime)) : 0.f;
	bRunning = false;
	const int64 RewardScore = bVictory ? TeamScore : TeamScore / 2;
	const auto* RewardSettings = GetDefault<UASRunRewardSettings>();
	FRandomStream Random(FMath::Rand());
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		auto* Player = It->Get();
		auto* Result = Player && Player->PlayerState ? Player->PlayerState->FindComponentByClass<UASRunResultComponent>() : nullptr;
		if (!Result) continue;
		FASRunResult Snapshot;
		Snapshot.RunId = RunId; Snapshot.bVictory = bVictory; Snapshot.TeamScore = TeamScore; Snapshot.PlayTimeSeconds = Duration;
		Snapshot.FailureReason = bVictory ? EASRunFailureReason::None : FailureReason;
		const auto* Profile = Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>();
		const auto* Quests = Player->PlayerState->FindComponentByClass<UASQuestComponent>();
		RewardSettings->RollModules(RewardScore, Quests,
			Profile ? Profile->GetPersonalDropModuleIds() : TArray<FName>(), Random, Snapshot.Modules, Snapshot.RewardError);
		if (!Snapshot.RewardError.IsEmpty()) UE_LOG(LogTemp, Error, TEXT("[RunRewards] %s"), *Snapshot.RewardError);
		Result->SetRunResult(Snapshot);
	}
	bFinalized = true;
	RefreshReturnReadiness();
}
void UASRunRewardComponent::RefreshReturnReadiness(const AController* Leaving)
{
	if (!GetOwner()->HasAuthority() || !bFinalized) return;
	bool bReady = true;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const auto* Player = It->Get();
		if (!Player || Player == Leaving || !Player->PlayerState) continue;
		if (const auto* Result = Player->PlayerState->FindComponentByClass<UASRunResultComponent>(); Result && Result->IsSavePending()) { bReady = false; break; }
	}
	if (bReturnReady != bReady) { bReturnReady = bReady; OnRep_ReturnReady(); GetOwner()->ForceNetUpdate(); }
}
void UASRunRewardComponent::OnRep_ReturnReady() { OnReturnReadinessChanged.Broadcast(); }
