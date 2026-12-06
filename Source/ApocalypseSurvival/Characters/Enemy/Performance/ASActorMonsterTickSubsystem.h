#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASActorMonsterTickSubsystem.generated.h"

class AASMonsterAIController;
class AASMonsterCharacter;
class UStateTreeAIComponent;
class UWidgetComponent;

/** Applies a distance-dependent tick cadence to living, non-boss Actor monsters on authority. */
UCLASS()
class APOCALYPSESURVIVAL_API UASActorMonsterTickSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void RegisterMonster(AASMonsterCharacter& Monster);
	void UnregisterMonster(AASMonsterCharacter& Monster);
	virtual void OnWorldEndPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	enum class ETier : uint8 { Unset, Near, Mid, Far };

	struct FTrackedMonster
	{
		TWeakObjectPtr<AASMonsterAIController> Controller;
		TWeakObjectPtr<UStateTreeAIComponent> StateTree;
		TWeakObjectPtr<UWidgetComponent> HealthBar;
		FDelegateHandle TargetChanged;
		FDelegateHandle AttackingChanged;
		FDelegateHandle HealthChanged;
		ETier Tier = ETier::Unset;
		double LastHitTime = -TNumericLimits<double>::Max();
		float OriginalMovementInterval = 0.0f;
		float OriginalControllerInterval = 0.0f;
		float OriginalTreeInterval = 0.0f;
		float OriginalWidgetInterval = 0.0f;
		bool bHealthBarSuppressed = false;
	};

	bool IsEligible(const AASMonsterCharacter& Monster) const;
	bool UpdateDistances(float DeltaTime);
	void ResumeFullRate(const TWeakObjectPtr<AASMonsterCharacter>& Monster, bool bHit);
	void ApplyTier(AASMonsterCharacter& Monster, FTrackedMonster& State, ETier Tier);
	void ApplyWidgetVisibility(FTrackedMonster& State, bool bOnScreen);
	void RestoreController(FTrackedMonster& State);
	void RemoveTracking(AASMonsterCharacter* Monster, FTrackedMonster& State, bool bRestorePawn);
	void StopTracking();

	void UpdateStateTreeTickHook();
	void RetainStateTreeCadence(UWorld* World, ELevelTick TickType, float DeltaTime);

	TMap<TWeakObjectPtr<AASMonsterCharacter>, FTrackedMonster> Monsters;
	TMap<TWeakObjectPtr<UStateTreeAIComponent>, float> ManagedStateTreeIntervals;
	FTSTicker::FDelegateHandle DistanceTicker;
	FDelegateHandle WorldTickEndHandle;
};
