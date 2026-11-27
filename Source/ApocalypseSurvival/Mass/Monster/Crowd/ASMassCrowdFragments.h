#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassCrowdFragments.generated.h"

USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterCrowdFragment : public FMassFragment
{
	GENERATED_BODY()

	FASTargetHandle FieldTarget;
	FVector2f FlowDirection = FVector2f::ZeroVector;
	float InvalidSampleSeconds = 0.0f;
	FVector2D ProgressAnchor = FVector2D::ZeroVector;
	float ProgressSeconds = 0.0f;
	float SqueezeRemainingSeconds = 0.0f;
	bool bFlowActive = false;
};
