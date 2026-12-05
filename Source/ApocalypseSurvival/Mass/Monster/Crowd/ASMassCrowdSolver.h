#pragma once

#include "CoreMinimal.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"

class UASMassCrowdSettings;
struct FASCrowdFrameStats;
struct FASCrowdObstacle;

struct FASCrowdSolverBody
{
	FVector2D Start = FVector2D::ZeroVector;
	FVector2D Proposed = FVector2D::ZeroVector;
	FVector2D Position = FVector2D::ZeroVector;
	FVector2D FlowDirection = FVector2D::ZeroVector;
	float Radius = 0.0f;
	float PairRadius = 0.0f;
	float ChaseSpeed = 0.0f;
	float Z = 0.0f;
	float Height = 0.0f;
	FASTargetHandle Target;
	uint64 StableId = 0;
	bool bFlow = false;
	bool bPairFixed = false;
	bool bObstacleExempt = false;
	bool bStandingReservation = false;
	bool bPlayer = false;
	int32 PairIterations = MAX_int32;
	bool bBodyContact = false;
	bool bStaticContact = false;
	bool bReportStats = true;
};

struct FASCrowdSolverQueries
{
	TFunction<bool(const FASCrowdSolverBody&, const FVector2D&)> IsStaticWalkable;
	TFunction<TOptional<FVector2D>(const FASCrowdSolverBody&, const FVector2D&)> ClampStatic;
	TFunction<TOptional<float>(const FASCrowdSolverBody&, const FVector2D&)> SampleTimeToGoal;
};

namespace ASMassCrowd
{
	/** Keep a valid start, or find the nearest walkable cell center within one cell. */
	TOptional<FVector2D> FindWalkableSolverStart(const FVector2D& Start, double CellSize,
		TFunctionRef<bool(const FVector2D&)> IsWalkable);

	/** An unset result means the start could not be recovered to a walkable cell. */
	TOptional<FVector2D> ClampWalkableSegment(const FVector2D& Start, const FVector2D& End, double CellSize,
		TFunctionRef<bool(const FVector2D&)> IsWalkable);

	void SolveBodies(TArrayView<FASCrowdSolverBody> Bodies, TConstArrayView<FASCrowdObstacle> Obstacles,
		const FASCrowdSolverQueries& Queries, const UASMassCrowdSettings& Settings, float DeltaTime,
		float ObstaclePadding, FASCrowdFrameStats& Stats, bool bLimitPairCorrection = true,
		TConstArrayView<FVector2D> PlayerLocations = {},
		TConstArrayView<ASMassMonsterBodyCollision::FBody> StandingReservations = {});
}
