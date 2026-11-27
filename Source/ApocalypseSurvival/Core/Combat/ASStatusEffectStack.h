#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "ASStatusEffectStack.generated.h"

USTRUCT()
struct FASStatusEffectStack
{
	GENERATED_BODY()

	UPROPERTY()
	FGameplayTag EffectTag;

	UPROPERTY()
	int32 StackCount = 0;

	bool operator==(const FASStatusEffectStack& Other) const = default;
};
