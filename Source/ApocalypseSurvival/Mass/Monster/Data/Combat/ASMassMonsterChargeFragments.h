#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "ASMassMonsterChargeFragments.generated.h"

/** Charge 종류에만 추가하는 개체별 돌진 진행 상태다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterChargeRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector LockedDirection = FVector::ForwardVector;
	float DistanceTraveled = 0.0f;
};
