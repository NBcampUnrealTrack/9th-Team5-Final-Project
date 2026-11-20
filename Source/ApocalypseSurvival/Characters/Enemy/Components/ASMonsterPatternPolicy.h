#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "UObject/Interface.h"
#include "ASMonsterPatternPolicy.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UASMonsterPatternPolicy : public UInterface
{
	GENERATED_BODY()
};

/**
 * Runtime pattern gating a monster-specific component can supply to the shared combat component.
 * The combat component finds the first owner component implementing this once and caches it,
 * so shared code never needs to know a concrete boss component. Defaults keep the generic behavior.
 */
class APOCALYPSESURVIVAL_API IASMonsterPatternPolicy
{
	GENERATED_BODY()

public:
	/** Extra gating on top of cooldown, weight and health range (e.g. phase or grip). */
	virtual bool AllowsPattern(const FASMonsterPatternEntry& Pattern) const { return true; }
	virtual float GetSelectionWeight(const FASMonsterPatternEntry& Pattern) const { return Pattern.SelectionWeight; }
	/** Server: called after a pattern ability is committed. */
	virtual void OnPatternStarted(FGameplayTag PatternId) {}
	/** Delay before the next pattern after this one ends. */
	virtual float GetPostAttackRecovery(FGameplayTag PatternId, float DefaultRecovery) const { return DefaultRecovery; }
};
