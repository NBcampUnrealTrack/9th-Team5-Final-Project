#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "ASHumanoidBossMeleeAbility.generated.h"

namespace ASHumanoidBossTags
{
	APOCALYPSESURVIVAL_API FGameplayTag GetBasicMeleeTag();
	APOCALYPSESURVIVAL_API FGameplayTag GetHeavyMeleeTag();
	APOCALYPSESURVIVAL_API FGameplayTag GetPhaseMeleeTag(bool bTwoHanded, int32 Variant);
	APOCALYPSESURVIVAL_API FGameplayTag GetPhaseSweepTag(bool bTwoHanded);
}

/** Fixed-direction, single-hit melee foundation. Combat values come from PatternSet. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossMeleeAbility : public UASHumanoidBossPatternAbility
{
	GENERATED_BODY()

public:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	virtual void StartWindupPresentation() override;
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const override;
	virtual bool ExecuteTelegraphedPattern() override;
	virtual void EndPattern(bool bWasCancelled) override;

private:
	friend class FASHumanoidBossGiantTimingTest;
	friend class FASHumanoidBossBasicTempoTest;
	bool ResolveConfig(FASHumanoidBossMeleeConfig& OutConfig) const;
	bool ResolveHitDelay(float& OutDelay) const;
	void FinishRecovery();
	UPROPERTY(Transient)
	FASHumanoidBossMeleeConfig ActiveConfig;
	FVector LockedFacing = FVector::ForwardVector;
	FVector LockedAttackOrigin = FVector::ZeroVector;
	FTimerHandle RecoveryTimer;
	bool bHitApplied = false;
	float WindupScale = 1;
};
