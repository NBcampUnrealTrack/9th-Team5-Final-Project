#pragma once

#include "CoreMinimal.h"
#include "NavMesh/RecastNavMesh.h"

class UWorld;

struct FASCrowdNavTile
{
	TBitArray<> Walkable;
	TArray<FIntPoint> RecastCoords;
	TArray<FNavTileRef> SourceRefs;
	uint32 Version = 0;
	int32 OffPlanePolysSkipped = 0;
	bool bStale = false;
};

namespace ASMassCrowdNavMeshBaker
{
	const ARecastNavMesh* FindNavMesh(UWorld& World);
	bool ProjectToNavMesh(UWorld& World, const ARecastNavMesh& NavMesh, const FVector& Location,
		FVector& OutLocation, float MinimumXYExtent = 0.0f);
	bool BakeTile(const ARecastNavMesh& NavMesh, FIntPoint Tile, float CellSize, float PlaneZ,
		float PlaneTolerance, FASCrowdNavTile& InOutTile);
	bool HasChangedRefs(const ARecastNavMesh& NavMesh, const FASCrowdNavTile& Tile);
}
