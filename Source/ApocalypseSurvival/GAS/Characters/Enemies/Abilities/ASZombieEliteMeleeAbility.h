#pragma once

#include "Characters/Enemy/Data/ASZombieElitePatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASZombieEliteMeleeAbility.generated.h"

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASZombieEliteMeleeAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

protected:
	virtual void BeginPatternWindup() override;
	virtual bool ExecutePatternEffect() override;
	virtual void EndPattern(bool bWasCancelled) override;

private:
	bool ResolveConfig();
	void FinishRecovery();

	UPROPERTY(Transient)
	FASZombieEliteMeleeConfig ActiveConfig;

	FTimerHandle RecoveryTimer;
};
