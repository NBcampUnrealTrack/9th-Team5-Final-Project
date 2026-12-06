#pragma once

#include "Characters/Enemy/Data/ASZombieBrutePatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "ASZombieBruteSlamAbility.generated.h"

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASZombieBruteSlamAbility : public UASHumanoidBossPatternAbility
{
	GENERATED_BODY()

public:
	UASZombieBruteSlamAbility();

	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const override;
	virtual void StartWindupPresentation() override;
	virtual bool ExecuteTelegraphedPattern() override;
	virtual void EndPattern(bool bWasCancelled) override;

private:
	void FinishRecovery();

	UPROPERTY(Transient)
	FASZombieBruteSlamConfig ActiveConfig;

	FTimerHandle RecoveryTimer;
};
