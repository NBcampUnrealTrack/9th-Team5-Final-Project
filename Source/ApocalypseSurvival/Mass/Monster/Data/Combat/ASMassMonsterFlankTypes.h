#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassMonsterFlankTypes.generated.h"

USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterFlankConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Flank")
	bool bUseFlankMovement = false;

	UPROPERTY(EditAnywhere, Category = "Flank", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float MinimumAngleDegrees = 60.0f;

	UPROPERTY(EditAnywhere, Category = "Flank", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float MaximumAngleDegrees = 120.0f;

	UPROPERTY(EditAnywhere, Category = "Flank", meta = (ClampMin = "0.0", Units = "cm"))
	float FlankEngageDistance = 450.0f;

	UPROPERTY(EditAnywhere, Category = "Flank", meta = (ClampMin = "0.0", Units = "cm"))
	float FlankGoalRadius = 250.0f;

	UPROPERTY(EditAnywhere, Category = "Flank", meta = (ClampMin = "0.01", Units = "s"))
	float FlankRefreshInterval = 0.3f;
};

USTRUCT()
struct FASMassMonsterFlankFragment : public FMassFragment
{
	GENERATED_BODY()

	FASTargetHandle Target;
	FVector FlankGoal = FVector::ZeroVector;
	double NextGoalRefreshTimeSeconds = 0.0;
	double NextPathRequestTimeSeconds = 0.0;
	float SignedAngleDegrees = 0.0f;
	bool bAngleInitialized = false;
	bool bHasFlankGoal = false;
};
