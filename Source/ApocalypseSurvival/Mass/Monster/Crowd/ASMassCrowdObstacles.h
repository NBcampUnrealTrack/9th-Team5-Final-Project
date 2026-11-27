#pragma once

#include "CoreMinimal.h"

struct FASCrowdObstacle
{
	FVector2D Center = FVector2D::ZeroVector;
	FVector2D BoxHalfExtent = FVector2D::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	double YawRadians = 0.0;
	float Radius = 0.0f;
	uint32 StableHash = 0;
	bool bIsBox = false;
};

namespace ASMassCrowdObstacles
{
	FVector CalculateCorrection(const FASCrowdObstacle& Obstacle, uint32 EntityHash,
		const FVector& AgentLocation, float AgentRadius, float Padding);

	double DistanceSquaredToShape(const FASCrowdObstacle& Obstacle, const FVector2D& Point, double Expansion = 0.0);
	bool Contains(const FASCrowdObstacle& Obstacle, const FVector2D& Point, double Expansion = 0.0);
	FBox2D GetBounds(const FASCrowdObstacle& Obstacle, double Expansion = 0.0);

	/** Returns the interval of segment parameters in [0,1] that lies inside the expanded shape. */
	bool ClipSegment(const FASCrowdObstacle& Obstacle, FVector2D Start, FVector2D End, double Expansion,
		double& OutEnter, double& OutExit);
}
