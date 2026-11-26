#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"

#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Engine/World.h"
#include "NavigationSystem.h"

namespace ASMassCrowdNavMeshBaker
{
	namespace
	{
		void ReadTileRefs(const ARecastNavMesh& NavMesh, TConstArrayView<FIntPoint> Coords,
			TArray<FNavTileRef>& OutRefs)
		{
			for (const FIntPoint Coord : Coords)
			{
				NavMesh.GetNavMeshTilesAt(Coord.X, Coord.Y, OutRefs);
			}

			OutRefs.Sort([](const FNavTileRef Left, const FNavTileRef Right)
			{
				return static_cast<uint64>(Left) < static_cast<uint64>(Right);
			});
		}
	}

	const ARecastNavMesh* FindNavMesh(UWorld& World)
	{
		check(IsInGameThread());
		UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
		return Navigation
			? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate))
			: nullptr;
	}

	bool ProjectToNavMesh(UWorld& World, const ARecastNavMesh& NavMesh, const FVector& Location,
		FVector& OutLocation, float MinimumXYExtent)
	{
		check(IsInGameThread());
		const UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
		FVector Extent = INVALID_NAVEXTENT;
		if (MinimumXYExtent > 0.0f)
		{
			Extent = NavMesh.GetDefaultQueryExtent();
			Extent.X = FMath::Max(Extent.X, static_cast<double>(MinimumXYExtent));
			Extent.Y = FMath::Max(Extent.Y, static_cast<double>(MinimumXYExtent));
		}
		FNavLocation Projected;
		if (!Navigation || !Navigation->ProjectPointToNavigation(Location, Projected, Extent, &NavMesh))
		{
			return false;
		}

		OutLocation = Projected.Location;
		return true;
	}

	bool BakeTile(const ARecastNavMesh& NavMesh, const FIntPoint Tile, const float CellSize,
		const float PlaneZ, const float PlaneTolerance, FASCrowdNavTile& InOutTile)
	{
		check(IsInGameThread());
		const int32 TileSize = ASMassCrowd::CacheTileSize;
		const FIntPoint TileOrigin = Tile * TileSize;
		const FVector BoundsMin(TileOrigin.X * CellSize, TileOrigin.Y * CellSize, PlaneZ - PlaneTolerance);
		const FVector BoundsMax((TileOrigin.X + TileSize) * CellSize, (TileOrigin.Y + TileSize) * CellSize,
			PlaneZ + PlaneTolerance);
		// A tile touching only an outer edge cannot contain any of this cache tile's cell centers.
		const FVector Inset(UE_KINDA_SMALL_NUMBER, UE_KINDA_SMALL_NUMBER, 0.0);
		FIntPoint FirstCoord;
		FIntPoint LastCoord;
		if (!NavMesh.GetNavMeshTileXY(BoundsMin + Inset, FirstCoord.X, FirstCoord.Y)
			|| !NavMesh.GetNavMeshTileXY(BoundsMax - Inset, LastCoord.X, LastCoord.Y))
		{
			return false;
		}

		FASCrowdNavTile Result;
		for (int32 Y = FMath::Min(FirstCoord.Y, LastCoord.Y); Y <= FMath::Max(FirstCoord.Y, LastCoord.Y); ++Y)
		{
			for (int32 X = FMath::Min(FirstCoord.X, LastCoord.X); X <= FMath::Max(FirstCoord.X, LastCoord.X); ++X)
			{
				Result.RecastCoords.Emplace(X, Y);
			}
		}
		ReadTileRefs(NavMesh, Result.RecastCoords, Result.SourceRefs);

		TArray<FNavPoly> NavPolys;
		for (const FNavTileRef TileRef : Result.SourceRefs)
		{
			NavMesh.GetPolysInTile(TileRef, NavPolys);
		}

		TArray<TArray<FVector>> Polygons;
		Polygons.Reserve(NavPolys.Num());
		for (const FNavPoly& Poly : NavPolys)
		{
			TArray<FVector> Vertices;
			if (NavMesh.GetPolyVerts(Poly.Ref, Vertices))
			{
				Polygons.Add(MoveTemp(Vertices));
			}
		}

		Result.OffPlanePolysSkipped = ASMassCrowdGrid::RasterizePolygons(Polygons, PlaneZ, PlaneTolerance,
			TileOrigin, Result.Walkable, CellSize, TileSize);
		Result.Version = InOutTile.Version + 1;
		InOutTile = MoveTemp(Result);
		return true;
	}

	bool HasChangedRefs(const ARecastNavMesh& NavMesh, const FASCrowdNavTile& Tile)
	{
		check(IsInGameThread());
		TArray<FNavTileRef> CurrentRefs;
		CurrentRefs.Reserve(Tile.SourceRefs.Num());
		ReadTileRefs(NavMesh, Tile.RecastCoords, CurrentRefs);
		return CurrentRefs != Tile.SourceRefs;
	}
}
