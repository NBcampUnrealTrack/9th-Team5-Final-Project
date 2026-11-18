#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "ASVenomSpiderPatternSet.generated.h"

/** 독거미의 할퀴기, 감속 장판, 고압 독액포 기본값을 제공한다. */
UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASVenomSpiderPatternSet : public UASMonsterPatternSet
{
	GENERATED_BODY()

public:
	UASVenomSpiderPatternSet();
};
