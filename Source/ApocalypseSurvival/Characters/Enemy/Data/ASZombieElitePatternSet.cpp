#include "Characters/Enemy/Data/ASZombieElitePatternSet.h"

#include "GAS/Characters/Enemies/Abilities/ASZombieEliteMeleeAbility.h"

UASZombieElitePatternSet::UASZombieElitePatternSet()
{
	bOverrideSelectionPolicy = true;
	SelectionPolicy = EASMonsterPatternSelectionPolicy::WeightedRandom;
	Behavior.bApproachUsingReadyPatternsOnly = true;
}

void UASZombieElitePatternSet::AddBasicMelee(const FGameplayTag PatternId)
{
	FASMonsterPatternEntry& Entry = PatternEntries.AddDefaulted_GetRef();
	Entry.PatternId = PatternId;
	Entry.AbilityClass = UASZombieEliteMeleeAbility::StaticClass();
	Entry.Cooldown = 0.0f;
	Entry.RuntimeConfig.InitializeAs<FASZombieEliteMeleeConfig>();
}
