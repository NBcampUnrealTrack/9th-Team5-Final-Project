#pragma once

#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "ASArmoredSpiderPatternSet.generated.h"

/** 갑각 거미 Data Asset의 세 가지 패턴과 기본 수치를 제공한다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASArmoredSpiderPatternSet : public UASMonsterPatternSet
{
	GENERATED_BODY()

public:
	UASArmoredSpiderPatternSet();
};
