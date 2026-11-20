#pragma once

#include "CoreMinimal.h"
#include "Modules/Data/ASModuleTypes.h"

class UAbilitySystemComponent;
class UASModuleSettings;

/** Effective contribution, shared by gameplay and every module tooltip. Raw saves remain unchanged. */
struct FASModuleEffectiveOption
{
	int32 RollIndex = INDEX_NONE;
	EASModuleStat Stat = EASModuleStat::None;
	float Ratio = 0.0f;
};

namespace ASModuleOptionValues
{
	/** Without a player ASC, preview legacy flat rolls against the attribute set's authored defaults. */
	bool Resolve(const FASModuleInstanceData& Instance, const UASModuleSettings& Settings,
		const UAbilitySystemComponent* ASC, TArray<FASModuleEffectiveOption>& OutOptions, FString& OutError);
	bool RebalanceSavedRoll(FASModuleOptionRoll& Roll, const UASModuleSettings& Settings, FString& OutError);
}
