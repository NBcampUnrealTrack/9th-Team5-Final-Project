#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassMonsterSummonFragments.generated.h"

/** Summon 종류에만 추가하는 개체별 소환 진행 상태다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterSummonRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector LockedTargetLocation = FVector::ZeroVector;
	FASTargetHandle LockedTarget;
	uint8 ActivationCount = 0;
	bool bUseFallbackMelee = false;
};
