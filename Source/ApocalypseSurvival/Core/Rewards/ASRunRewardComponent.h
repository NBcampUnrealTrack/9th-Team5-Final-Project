#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/Rewards/ASRunRewardTypes.h"
#include "ASRunRewardComponent.generated.h"

class UASMonsterDefinition;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASRunReturnReadinessChanged);

/** Server-only score accumulator on GameState. Only return readiness is replicated. */
UCLASS()
class APOCALYPSESURVIVAL_API UASRunRewardComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UASRunRewardComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	void StartRun();
	static void ReportMonsterDefeated(UWorld* World, const UASMonsterDefinition* Definition, bool bScheduledBoss = false);
	void FinishRun(bool bVictory, EASRunFailureReason FailureReason = EASRunFailureReason::None);
	void RefreshReturnReadiness(const AController* Leaving = nullptr);
	UFUNCTION(BlueprintPure, Category="Run Rewards") bool CanReturnToLobby() const { return bReturnReady; }
	UPROPERTY(BlueprintAssignable) FASRunReturnReadinessChanged OnReturnReadinessChanged;
private:
	UFUNCTION() void OnRep_ReturnReady();
	UPROPERTY(ReplicatedUsing=OnRep_ReturnReady) bool bReturnReady = false;
	FGuid RunId;
	int64 TeamScore = 0;
	double StartTime = 0.;
	bool bRunning = false;
	bool bFinalized = false;
};
