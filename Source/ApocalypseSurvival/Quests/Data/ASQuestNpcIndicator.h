#pragma once

#include "CoreMinimal.h"
#include "ASQuestNpcIndicator.generated.h"

UENUM(BlueprintType)
enum class EASQuestNpcIndicator : uint8
{
	None,
	Available,
	ReadyToTurnIn
};
