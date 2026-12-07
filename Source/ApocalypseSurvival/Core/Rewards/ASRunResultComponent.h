#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/Framework/ASGameTypes.h"
#include "Core/Rewards/ASRunRewardTypes.h"
#include "ASRunResultComponent.generated.h"

class AGameStateBase;
class AASGameState;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASRunResultChanged);

/** One authoritative result and one idempotent local save transaction per player. */
UCLASS()
class APOCALYPSESURVIVAL_API UASRunResultComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UASRunResultComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void SetRunResult(const FASRunResult& Snapshot);
	void ResetForNewRun();
	bool CanPresentResult() const;
	UFUNCTION(BlueprintPure, Category="Run Rewards") FASRunResult GetResult() const { return Result; }
	UFUNCTION(BlueprintPure, Category="Run Rewards") bool AreRewardsSaved() const { return bLocalSaved; }
	UFUNCTION(BlueprintPure, Category="Run Rewards") FString GetSaveError() const { return LocalSaveError; }
	UFUNCTION(BlueprintCallable, Category="Run Rewards") void RetrySaveRewards();
	bool IsSavePending() const { return Result.RunId.IsValid() && Result.RewardError.IsEmpty() && !bSaveAcknowledged; }
	UPROPERTY(BlueprintAssignable) FASRunResultChanged OnResultChanged;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	void BindGameState(AGameStateBase* State);
	void TryPresentResult();
	UFUNCTION() void HandlePhase(EGamePhase Phase);
	UFUNCTION() void OnRep_Result();
	UFUNCTION(Client, Reliable) void ClientReceiveResult(const FASRunResult& Snapshot);
	UFUNCTION(Server, Reliable) void ServerConfirmSaved(FGuid Id);
	UPROPERTY(ReplicatedUsing=OnRep_Result) FASRunResult Result;
	TWeakObjectPtr<AASGameState> BoundState;
	FGuid LocalRunId;
	bool bLocalSaved = false;
	bool bSaveAcknowledged = false;
	FString LocalSaveError;
};
