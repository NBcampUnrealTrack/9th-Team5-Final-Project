#pragma once

#include "CoreMinimal.h"

namespace ASMassCrowd
{
	inline constexpr int32 CacheTileSize = 32;

	int32 GetDebugMode();
	TOptional<FVector2D> GetDebugCenter();
	float GetDebugRadius();
	bool IsSolverParallel();
}

enum class EASCrowdOverlapPair : uint8
{
	FreeFree,
	FreeFixed,
	FixedFixed,
	MonsterPlayer,
	Count
};

struct FASCrowdOverlapStats
{
	static constexpr int32 PairCount = static_cast<int32>(EASCrowdOverlapPair::Count);

	double AgentSeconds = 0.0;
	double NearPlayerAgentSeconds = 0.0;
	double FarFromPlayersAgentSeconds = 0.0;
	// A monster contributes once to the total, and once to each violated pair category it touches.
	double NearByPair[PairCount]{};
	double FarByPair[PairCount]{};

	void Add(const FASCrowdOverlapStats& Other)
	{
		AgentSeconds += Other.AgentSeconds;
		NearPlayerAgentSeconds += Other.NearPlayerAgentSeconds;
		FarFromPlayersAgentSeconds += Other.FarFromPlayersAgentSeconds;
		for (int32 Pair = 0; Pair < PairCount; ++Pair)
		{
			NearByPair[Pair] += Other.NearByPair[Pair];
			FarByPair[Pair] += Other.FarByPair[Pair];
		}
	}
};

struct FASCrowdFrameStats
{
	int32 ActiveFields = 0;
	int32 FlowAgents = 0;
	int32 NonFlowAgents = 0;
	int32 ChasingAgents = 0;
	int32 Enters = 0;
	int32 Exits = 0;
	int32 SolverPairs = 0;
	int32 NavClamps = 0;
	int32 SqueezeActive = 0;
	int32 SqueezeActivations = 0;
	int32 ActiveObstacles = 0;
	int32 StaleTiles = 0;
	int32 Rebakes = 0;
	int32 OffPlanePolysSkipped = 0;
	int32 TileValidations = 0;
	int32 ObstaclePenetrations = 0;
	int32 ExemptInsideObstacleAgentFrames = 0;
	int32 StaticViolationAgentFrames = 0;
	int32 UnresolvedObstacleOverlapAgentFrames = 0;
	int32 BlockingFromFlow = 0;
	float MaxDensity = 0.0f;
	float SolverMs = 0.0f;
	float MaxOverlapFraction = 0.0f;
	FASCrowdOverlapStats ExcessOverlap;
	float StaleTileSeconds = 0.0f;
	TOptional<double> PlaneZ;
	TArray<double> FieldBuildMs;
	TArray<double> FieldSwapLatencySeconds;
	TArray<double> TileRebakeLatencySeconds;
};
