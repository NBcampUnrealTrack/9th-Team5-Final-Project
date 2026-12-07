#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "ASMassMonsterChargeFragments.generated.h"

class AASMonsterAttackIndicatorActor;

/** An authoritative segment of the current charge, evaluated by the server and client presentation. */
USTRUCT()
struct FASMassMonsterChargeTrajectory
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	FVector Origin = FVector::ZeroVector;

	UPROPERTY(Transient)
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(Transient)
	double LaunchServerTime = 0.0;

	UPROPERTY(Transient)
	float Duration = 0.0f;

	UPROPERTY(Transient)
	float SlowDuration = 0.0f;

	UPROPERTY(Transient)
	float SlowMultiplier = 1.0f;

	UPROPERTY(Transient)
	float MaxDistance = 0.0f;

	FVector GetLocationAtTime(const double ServerTime) const
	{
		const double TravelTime = FMath::Clamp(ServerTime - LaunchServerTime, 0.0, static_cast<double>(Duration));
		const double SlowedTime = FMath::Min(TravelTime, static_cast<double>(SlowDuration));
		const double MoveTime = TravelTime - SlowedTime * (1.0 - SlowMultiplier);
		return Origin + (Velocity * MoveTime).GetClampedToMaxSize(MaxDistance);
	}

	FVector GetEndLocation() const
	{
		return GetLocationAtTime(LaunchServerTime + Duration);
	}

	bool operator==(const FASMassMonsterChargeTrajectory& Other) const = default;
};

/** Charge 종류에만 추가하는 개체별 돌진 진행 상태다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterChargeRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	FASMassMonsterChargeTrajectory Trajectory;
	FVector LaneOrigin = FVector::ZeroVector;
	FVector LaneEnd = FVector::ZeroVector;
	double LastMovementSampleTime = 0.0;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> Indicator;
};
