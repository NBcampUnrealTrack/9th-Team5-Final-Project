#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/BitArray.h"
#include "Math/IntPoint.h"
#include "Math/Vector.h"
#include "Math/Vector2D.h"

struct FASCrowdGridBuildInput
{
	FIntPoint OriginCell = FIntPoint::ZeroValue;
	int32 Size = 0;
	float CellSize = 50.0f;
	TBitArray<> Walkable;
	TArray<float> Density;
	TArray<float> ObstacleCostSeconds;
	TArray<int32> GoalCells;
	FVector2D GoalLocation = FVector2D::ZeroVector;
	float FreeFlowDensity = 0.30f;
	float JamDensity = 0.80f;
	float MinSpeedFactor = 0.15f;
	float ReferenceSpeed = 300.0f;
	float WallCostSeconds = 0.6f;
	float WallClearanceCm = 120.0f;
};

struct FASCrowdGridBuildOutput
{
	TArray<float> TimeToGoal;
	TArray<FVector2f> Direction;
};

namespace ASMassCrowdGrid
{
	FIntPoint WorldToCell(const FVector2D& Position, float CellSize);
	FVector2D CellCenter(FIntPoint Cell, float CellSize);

	int32 RasterizePolygons(TConstArrayView<TArray<FVector>> Polys, float PlaneZ, float Tolerance,
		FIntPoint TileOrigin, TBitArray<>& OutWalkable, float CellSize = 50.0f, int32 TileSize = 32);

	void AddObstacleCrossingCost(FASCrowdGridBuildInput& Input, const FVector2D& Center,
		const FVector2D& BoxHalfExtent, double YawRadians, double Radius, bool bIsBox, float CrossingCostSeconds);
	void SelectGoalCells(FASCrowdGridBuildInput& Input, const FVector2D& TargetLocation, float GoalRadiusCm);
	void SelectObstacleGoalCells(FASCrowdGridBuildInput& Input, const FVector2D& Center, const FVector2D& BoxHalfExtent,
		double YawRadians, double Radius, bool bIsBox, float GoalRadiusCm);
	void Build(const FASCrowdGridBuildInput& Input, FASCrowdGridBuildOutput& Output);
	bool Sample(FIntPoint OriginCell, int32 Size, float CellSize, const TBitArray<>& Walkable,
		TConstArrayView<float> TimeToGoal, TConstArrayView<FVector2f> Direction, const FVector2D& Position,
		FVector2f& OutDirection, float& OutTime);

	void AccumulateDensity(FIntPoint OriginCell, int32 Size, float CellSize, const FVector2D& Position,
		float Radius, TArrayView<float> FrameDensity);
	void SmoothDensity(TArrayView<float> Density, TConstArrayView<float> FrameDensity, float DeltaTime,
		float SmoothingSeconds);
}
