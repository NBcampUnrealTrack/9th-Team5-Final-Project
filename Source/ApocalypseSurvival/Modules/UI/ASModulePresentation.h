#pragma once
#include "CoreMinimal.h"
#include "Modules/Data/ASModuleTypes.h"
class UAbilitySystemComponent;

/** Shared text for equipment cards, inventory tooltips and the selected module details. */
struct FASModulePresentation
{
	FText Name;
	FText Description;
	FText Category;
	TArray<FText> Options;
	FText Effects;
	FText Tooltip;
};

namespace ASModulePresentation
{
	FASModulePresentation Build(const FASModuleInstanceData& Instance);
	FASModulePresentation BuildWithAbilitySystem(const FASModuleInstanceData& Instance, const UAbilitySystemComponent* ASC);
}
