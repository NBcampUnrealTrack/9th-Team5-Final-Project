#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"

#include <limits>

namespace
{
	constexpr float UnreachableTime = std::numeric_limits<float>::infinity();
	constexpr float DiagonalLength = 1.41421356237f;
	enum : int32
	{
		PositiveXLink,
		PositiveYLink,
		NegativeXLink,
		NegativeYLink,
		CardinalCount
	};
	const FIntPoint NeighborSteps[] = {
		{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {-1, -1}, {1, -1}
	};
	constexpr int32 NeighborCount = UE_ARRAY_COUNT(NeighborSteps);

	bool IsInside(FIntPoint Cell, int32 Size)
	{
		return Cell.X >= 0 && Cell.Y >= 0 && Cell.X < Size && Cell.Y < Size;
	}

	int32 IndexOf(FIntPoint Cell, int32 Size)
	{
		return Cell.Y * Size + Cell.X;
	}

	FIntPoint CellOf(int32 Index, int32 Size)
	{
		return FIntPoint(Index % Size, Index / Size);
	}

	bool IsWalkable(const TBitArray<>& Walkable, FIntPoint Cell, int32 Size)
	{
		return IsInside(Cell, Size) && Walkable[IndexOf(Cell, Size)];
	}

	bool CanStep(const TBitArray<>& Walkable, FIntPoint From, FIntPoint To, int32 Size)
	{
		if (!IsWalkable(Walkable, To, Size))
		{
			return false;
		}
		return From.X == To.X || From.Y == To.Y
			|| (IsWalkable(Walkable, FIntPoint(To.X, From.Y), Size)
				&& IsWalkable(Walkable, FIntPoint(From.X, To.Y), Size));
	}

	FIntPoint LowerCell(const FVector2D& CellSpace)
	{
		return FIntPoint(FMath::FloorToInt32(CellSpace.X), FMath::FloorToInt32(CellSpace.Y));
	}

	struct FBilinearStencil
	{
		FIntPoint Lower;
		double XFraction;
		double YFraction;
	};

	FBilinearStencil CenteredStencil(const FVector2D& Position, FIntPoint Origin, float CellSize)
	{
		const FVector2D Grid = Position / CellSize - FVector2D(Origin.X + 0.5, Origin.Y + 0.5);
		const FIntPoint Lower = LowerCell(Grid);
		return {Lower, Grid.X - Lower.X, Grid.Y - Lower.Y};
	}

	FVector2D RotatedBoxBounds(const FVector2D& HalfExtent, double Cosine, double Sine)
	{
		const double CosineMagnitude = FMath::Abs(Cosine);
		const double SineMagnitude = FMath::Abs(Sine);
		return FVector2D(CosineMagnitude * HalfExtent.X + SineMagnitude * HalfExtent.Y,
			SineMagnitude * HalfExtent.X + CosineMagnitude * HalfExtent.Y);
	}

	FVector2D ToBoxLocal(const FVector2D& Relative, double Cosine, double Sine)
	{
		return FVector2D(Cosine * Relative.X + Sine * Relative.Y, -Sine * Relative.X + Cosine * Relative.Y);
	}

	bool IsInsideConvexPolygonXY(const TArray<FVector>& Polygon, const FVector2D& Point)
	{
		bool bPositive = false;
		bool bNegative = false;
		for (int32 Index = 0; Index < Polygon.Num(); ++Index)
		{
			const FVector& Start = Polygon[Index];
			const FVector& End = Polygon[(Index + 1) % Polygon.Num()];
			const double Cross = (End.X - Start.X) * (Point.Y - Start.Y) - (End.Y - Start.Y) * (Point.X - Start.X);
			bPositive |= Cross > UE_DOUBLE_SMALL_NUMBER;
			bNegative |= Cross < -UE_DOUBLE_SMALL_NUMBER;
			if (bPositive && bNegative)
			{
				return false;
			}
		}
		return bPositive || bNegative;
	}

	TArray<uint8> BuildNeighborMasks(const FASCrowdGridBuildInput& Input)
	{
		TArray<uint8> Masks;
		Masks.SetNumZeroed(Input.Walkable.Num());
		for (int32 Index = 0; Index < Masks.Num(); ++Index)
		{
			if (!Input.Walkable[Index])
			{
				continue;
			}
			const FIntPoint Cell = CellOf(Index, Input.Size);
			for (int32 Link = 0; Link < NeighborCount; ++Link)
			{
				if (CanStep(Input.Walkable, Cell, Cell + NeighborSteps[Link], Input.Size))
				{
					Masks[Index] |= static_cast<uint8>(1u << Link);
				}
			}
		}
		return Masks;
	}

	void UpdateWallDistance(TArray<float>& Distances, FIntPoint Cell, FIntPoint Neighbor, int32 Size, float StepLength)
	{
		if (IsInside(Neighbor, Size))
		{
			float& Distance = Distances[IndexOf(Cell, Size)];
			Distance = FMath::Min(Distance, Distances[IndexOf(Neighbor, Size)] + StepLength);
		}
	}

	TArray<float> WallDistances(const FASCrowdGridBuildInput& Input)
	{
		TArray<float> Distances;
		Distances.SetNumUninitialized(Input.Walkable.Num());
		for (int32 Index = 0; Index < Distances.Num(); ++Index)
		{
			Distances[Index] = Input.Walkable[Index] ? UnreachableTime : 0.0f;
		}
		for (int32 Y = 0; Y < Input.Size; ++Y)
		{
			for (int32 X = 0; X < Input.Size; ++X)
			{
				const FIntPoint Cell(X, Y);
				UpdateWallDistance(Distances, Cell, FIntPoint(X - 1, Y), Input.Size, 1.0f);
				UpdateWallDistance(Distances, Cell, FIntPoint(X, Y - 1), Input.Size, 1.0f);
				UpdateWallDistance(Distances, Cell, FIntPoint(X - 1, Y - 1), Input.Size, DiagonalLength);
				UpdateWallDistance(Distances, Cell, FIntPoint(X + 1, Y - 1), Input.Size, DiagonalLength);
			}
		}
		for (int32 Y = Input.Size - 1; Y >= 0; --Y)
		{
			for (int32 X = Input.Size - 1; X >= 0; --X)
			{
				const FIntPoint Cell(X, Y);
				UpdateWallDistance(Distances, Cell, FIntPoint(X + 1, Y), Input.Size, 1.0f);
				UpdateWallDistance(Distances, Cell, FIntPoint(X, Y + 1), Input.Size, 1.0f);
				UpdateWallDistance(Distances, Cell, FIntPoint(X + 1, Y + 1), Input.Size, DiagonalLength);
				UpdateWallDistance(Distances, Cell, FIntPoint(X - 1, Y + 1), Input.Size, DiagonalLength);
			}
		}
		return Distances;
	}

	TArray<float> CellCosts(const FASCrowdGridBuildInput& Input)
	{
		TArray<float> Costs = WallDistances(Input);
		const float DensityRange = FMath::Max(Input.JamDensity - Input.FreeFlowDensity, UE_SMALL_NUMBER);
		const float WallClearance = FMath::Max(Input.WallClearanceCm, UE_SMALL_NUMBER);
		const float MinSpeed = FMath::Clamp(Input.MinSpeedFactor, UE_SMALL_NUMBER, 1.0f);
		const float ReferenceSpeed = FMath::Max(Input.ReferenceSpeed, UE_SMALL_NUMBER);
		const float WallCostSeconds = FMath::Max(Input.WallCostSeconds, 0.0f);
		for (int32 Index = 0; Index < Costs.Num(); ++Index)
		{
			const float Density = Input.Density.IsValidIndex(Index) && FMath::IsFinite(Input.Density[Index])
				? Input.Density[Index] : 0.0f;
			const float Congestion = FMath::Clamp((Density - Input.FreeFlowDensity) / DensityRange, 0.0f, 1.0f);
			const float SpeedFactor = FMath::Lerp(1.0f, MinSpeed, Congestion);
			const float WallDistanceCm = Costs[Index] * Input.CellSize;
			const float WallCost = WallCostSeconds * FMath::Square(FMath::Max(0.0f, 1.0f - WallDistanceCm / WallClearance));
			const float ObstacleCost = Input.ObstacleCostSeconds.IsValidIndex(Index) ? Input.ObstacleCostSeconds[Index] : 0.0f;
			Costs[Index] = 1.0f / (ReferenceSpeed * SpeedFactor) + (WallCost + ObstacleCost) / Input.CellSize;
		}
		return Costs;
	}

	struct FOpenCell
	{
		int32 Index;
		float Time;

		bool operator<(const FOpenCell& Other) const
		{
			return Time < Other.Time;
		}
	};
}

FIntPoint ASMassCrowdGrid::WorldToCell(const FVector2D& Position, float CellSize)
{
	return LowerCell(Position / CellSize);
}

FVector2D ASMassCrowdGrid::CellCenter(FIntPoint Cell, float CellSize)
{
	return FVector2D(Cell.X + 0.5, Cell.Y + 0.5) * CellSize;
}

int32 ASMassCrowdGrid::RasterizePolygons(TConstArrayView<TArray<FVector>> Polys, float PlaneZ, float Tolerance,
	FIntPoint TileOrigin, TBitArray<>& OutWalkable, float CellSize, int32 TileSize)
{
	OutWalkable.Init(false, TileSize * TileSize);
	int32 OffPlanePolys = 0;
	for (const TArray<FVector>& Polygon : Polys)
	{
		if (Polygon.Num() < 3)
		{
			continue;
		}
		FVector2D Minimum(Polygon[0].X, Polygon[0].Y);
		FVector2D Maximum = Minimum;
		double SumZ = 0.0;
		for (const FVector& Vertex : Polygon)
		{
			Minimum.X = FMath::Min(Minimum.X, Vertex.X);
			Minimum.Y = FMath::Min(Minimum.Y, Vertex.Y);
			Maximum.X = FMath::Max(Maximum.X, Vertex.X);
			Maximum.Y = FMath::Max(Maximum.Y, Vertex.Y);
			SumZ += Vertex.Z;
		}
		if (FMath::Abs(SumZ / Polygon.Num() - PlaneZ) > Tolerance)
		{
			++OffPlanePolys;
			continue;
		}
		const FIntPoint First = WorldToCell(Minimum, CellSize) - TileOrigin;
		const FIntPoint Last = WorldToCell(Maximum, CellSize) - TileOrigin;
		for (int32 Y = FMath::Max(0, First.Y); Y <= FMath::Min(TileSize - 1, Last.Y); ++Y)
		{
			for (int32 X = FMath::Max(0, First.X); X <= FMath::Min(TileSize - 1, Last.X); ++X)
			{
				const FIntPoint Cell(X, Y);
				if (IsInsideConvexPolygonXY(Polygon, CellCenter(TileOrigin + Cell, CellSize)))
				{
					OutWalkable[IndexOf(Cell, TileSize)] = true;
				}
			}
		}
	}
	return OffPlanePolys;
}

void ASMassCrowdGrid::AddObstacleCrossingCost(FASCrowdGridBuildInput& Input, const FVector2D& Center,
	const FVector2D& BoxHalfExtent, double YawRadians, double Radius, bool bIsBox, float CrossingCostSeconds)
{
	if (!FMath::IsFinite(CrossingCostSeconds) || CrossingCostSeconds <= 0.0f || Input.CellSize <= 0.0f ||
		(bIsBox ? BoxHalfExtent.X <= 0.0 || BoxHalfExtent.Y <= 0.0 : Radius <= 0.0))
	{
		return;
	}
	const FIntPoint OriginCell = Input.OriginCell;
	const int32 Size = Input.Size;
	const float CellSize = Input.CellSize;
	if (Input.ObstacleCostSeconds.IsEmpty())
	{
		Input.ObstacleCostSeconds.Init(0.0f, Size * Size);
	}
	check(Input.ObstacleCostSeconds.Num() == Size * Size);

	const double HalfCellSize = 0.5 * CellSize;
	const double Cosine = FMath::Cos(YawRadians);
	const double Sine = FMath::Sin(YawRadians);
	const FVector2D WorldHalfExtent = bIsBox ? RotatedBoxBounds(BoxHalfExtent, Cosine, Sine) : FVector2D(Radius);
	const FVector2D WorldOverlapLimit = WorldHalfExtent + FVector2D(HalfCellSize);
	const FVector2D LocalOverlapLimit = BoxHalfExtent + FVector2D(HalfCellSize * (FMath::Abs(Cosine) + FMath::Abs(Sine)));
	const FIntPoint WorldFirst = WorldToCell(Center - WorldHalfExtent, CellSize);
	const FIntPoint WorldLast = WorldToCell(Center + WorldHalfExtent, CellSize);
	const auto OverlapsCell = [&](FIntPoint WorldCell)
	{
		const FVector2D Relative = CellCenter(WorldCell, CellSize) - Center;
		const FVector2D WorldDistance(FMath::Abs(Relative.X), FMath::Abs(Relative.Y));
		if (bIsBox)
		{
			// All four axes must overlap with positive area.
			const FVector2D Local = ToBoxLocal(Relative, Cosine, Sine);
			return WorldDistance.X < WorldOverlapLimit.X && WorldDistance.Y < WorldOverlapLimit.Y &&
				FMath::Abs(Local.X) < LocalOverlapLimit.X && FMath::Abs(Local.Y) < LocalOverlapLimit.Y;
		}
		const FVector2D ClosestDelta(FMath::Max(0.0, WorldDistance.X - HalfCellSize),
			FMath::Max(0.0, WorldDistance.Y - HalfCellSize));
		return ClosestDelta.SizeSquared() < FMath::Square(Radius);
	};

	// Normalize across the center row or column closest to the short axis, even when this Field clips the obstacle.
	const FVector2D ShortAxis = BoxHalfExtent.X <= BoxHalfExtent.Y ? FVector2D(Cosine, Sine) : FVector2D(-Sine, Cosine);
	const bool bCrossAlongX = !bIsBox || FMath::Abs(ShortAxis.X) >= FMath::Abs(ShortAxis.Y);
	const FIntPoint CenterCell = WorldToCell(Center, CellSize);
	const int32 FirstAlong = bCrossAlongX ? WorldFirst.X : WorldFirst.Y;
	const int32 LastAlong = bCrossAlongX ? WorldLast.X : WorldLast.Y;
	int32 ShortSideCells = 0;
	for (int32 Along = FirstAlong; Along <= LastAlong; ++Along)
	{
		const FIntPoint WorldCell = bCrossAlongX ? FIntPoint(Along, CenterCell.Y) : FIntPoint(CenterCell.X, Along);
		ShortSideCells += OverlapsCell(WorldCell) ? 1 : 0;
	}
	const float CostPerCell = CrossingCostSeconds / FMath::Max(1, ShortSideCells);
	const FIntPoint First = WorldFirst - OriginCell;
	const FIntPoint Last = WorldLast - OriginCell;
	for (int32 Y = FMath::Max(0, First.Y); Y <= FMath::Min(Size - 1, Last.Y); ++Y)
	{
		for (int32 X = FMath::Max(0, First.X); X <= FMath::Min(Size - 1, Last.X); ++X)
		{
			const FIntPoint Cell(X, Y);
			if (OverlapsCell(OriginCell + Cell))
			{
				Input.ObstacleCostSeconds[IndexOf(Cell, Size)] += CostPerCell;
			}
		}
	}
}

void ASMassCrowdGrid::SelectGoalCells(FASCrowdGridBuildInput& Input, const FVector2D& TargetLocation, float GoalRadiusCm)
{
	Input.GoalCells.Reset();
	Input.GoalLocation = TargetLocation;
	const FIntPoint TargetCell = WorldToCell(TargetLocation, Input.CellSize) - Input.OriginCell;
	if (!IsInside(TargetCell, Input.Size))
	{
		return;
	}

	const FVector2D Radius(GoalRadiusCm, GoalRadiusCm);
	const FIntPoint Minimum = WorldToCell(TargetLocation - Radius, Input.CellSize) - Input.OriginCell;
	const FIntPoint Maximum = WorldToCell(TargetLocation + Radius, Input.CellSize) - Input.OriginCell;
	TBitArray<> Candidates(false, Input.Walkable.Num());
	const double GoalRadiusSquared = FMath::Square(static_cast<double>(GoalRadiusCm));
	double ClosestDistanceSquared = std::numeric_limits<double>::infinity();
	int32 ClosestIndex = INDEX_NONE;
	int32 CandidateCount = 0;
	for (int32 Y = FMath::Max(0, Minimum.Y); Y <= FMath::Min(Input.Size - 1, Maximum.Y); ++Y)
	{
		for (int32 X = FMath::Max(0, Minimum.X); X <= FMath::Min(Input.Size - 1, Maximum.X); ++X)
		{
			const FIntPoint Cell(X, Y);
			const int32 Index = IndexOf(Cell, Input.Size);
			const double DistanceSquared = FVector2D::DistSquared(TargetLocation, CellCenter(Input.OriginCell + Cell, Input.CellSize));
			if (Input.Walkable[Index] && DistanceSquared <= GoalRadiusSquared)
			{
				Candidates[Index] = true;
				++CandidateCount;
				if (DistanceSquared < ClosestDistanceSquared)
				{
					ClosestDistanceSquared = DistanceSquared;
					ClosestIndex = Index;
				}
			}
		}
	}
	if (ClosestIndex == INDEX_NONE)
	{
		return;
	}

	// Diagonal links require the two cardinal side cells, so cardinal traversal finds the same components.
	TBitArray<> Visited(false, Input.Walkable.Num());
	TArray<int32> Frontier = {ClosestIndex};
	Visited[ClosestIndex] = true;
	for (int32 Cursor = 0; Cursor < Frontier.Num() && Input.GoalCells.Num() < CandidateCount; ++Cursor)
	{
		const int32 Index = Frontier[Cursor];
		if (Candidates[Index])
		{
			Input.GoalCells.Add(Index);
		}
		const FIntPoint Cell = CellOf(Index, Input.Size);
		for (int32 Link = 0; Link < CardinalCount; ++Link)
		{
			const FIntPoint Next = Cell + NeighborSteps[Link];
			if (IsInside(Next, Input.Size))
			{
				const int32 NeighborIndex = IndexOf(Next, Input.Size);
				if (!Visited[NeighborIndex] && Input.Walkable[NeighborIndex])
				{
					Visited[NeighborIndex] = true;
					Frontier.Add(NeighborIndex);
				}
			}
		}
	}
}

void ASMassCrowdGrid::SelectObstacleGoalCells(FASCrowdGridBuildInput& Input, const FVector2D& Center,
	const FVector2D& BoxHalfExtent, double YawRadians, double Radius, bool bIsBox, float GoalRadiusCm)
{
	Input.GoalCells.Reset();
	Input.GoalLocation = Center;
	if (!IsInside(WorldToCell(Center, Input.CellSize) - Input.OriginCell, Input.Size))
	{
		return;
	}
	const double Cosine = FMath::Cos(YawRadians);
	const double Sine = FMath::Sin(YawRadians);
	const FVector2D WorldHalfExtent = bIsBox ? RotatedBoxBounds(BoxHalfExtent, Cosine, Sine) : FVector2D(Radius);
	const FVector2D SearchHalfExtent = WorldHalfExtent + FVector2D(GoalRadiusCm);
	const FIntPoint First = WorldToCell(Center - SearchHalfExtent, Input.CellSize) - Input.OriginCell;
	const FIntPoint Last = WorldToCell(Center + SearchHalfExtent, Input.CellSize) - Input.OriginCell;
	const double GoalRadiusSquared = FMath::Square(static_cast<double>(GoalRadiusCm));
	for (int32 Y = FMath::Max(0, First.Y); Y <= FMath::Min(Input.Size - 1, Last.Y); ++Y)
	{
		for (int32 X = FMath::Max(0, First.X); X <= FMath::Min(Input.Size - 1, Last.X); ++X)
		{
			const FIntPoint Cell(X, Y);
			const int32 Index = IndexOf(Cell, Input.Size);
			if (!Input.Walkable[Index])
			{
				continue;
			}
			const FVector2D Relative = CellCenter(Input.OriginCell + Cell, Input.CellSize) - Center;
			double DistanceSquared = 0.0;
			if (bIsBox)
			{
				const FVector2D Local = ToBoxLocal(Relative, Cosine, Sine);
				const double OutsideX = FMath::Max(0.0, FMath::Abs(Local.X) - BoxHalfExtent.X);
				const double OutsideY = FMath::Max(0.0, FMath::Abs(Local.Y) - BoxHalfExtent.Y);
				DistanceSquared = FMath::Square(OutsideX) + FMath::Square(OutsideY);
			}
			else
			{
				DistanceSquared = FMath::Square(FMath::Max(0.0, Relative.Size() - Radius));
			}
			// Cells inside the target's body can be walkable, but only its exterior is an approach goal.
			if (DistanceSquared > 0.0 && DistanceSquared <= GoalRadiusSquared)
			{
				Input.GoalCells.Add(Index);
			}
		}
	}
}

void ASMassCrowdGrid::Build(const FASCrowdGridBuildInput& Input, FASCrowdGridBuildOutput& Output)
{
	const int32 CellCount = Input.Size * Input.Size;
	Output.TimeToGoal.Init(UnreachableTime, CellCount);
	Output.Direction.Init(FVector2f::ZeroVector, CellCount);
	if (Input.Walkable.Num() != CellCount || Input.GoalCells.IsEmpty() || Input.CellSize <= 0.0f)
	{
		return;
	}

	const TArray<uint8> NeighborMasks = BuildNeighborMasks(Input);
	const TArray<float> Costs = CellCosts(Input);
	int32 NeighborOffsets[NeighborCount];
	float EdgeLengths[NeighborCount];
	for (int32 Link = 0; Link < NeighborCount; ++Link)
	{
		NeighborOffsets[Link] = IndexOf(NeighborSteps[Link], Input.Size);
		const float StepLength = Link < CardinalCount ? 1.0f : DiagonalLength;
		EdgeLengths[Link] = StepLength * Input.CellSize;
	}

	TArray<FOpenCell> Heap;
	Heap.Reserve(Input.Size * 4);
	for (const int32 GoalIndex : Input.GoalCells)
	{
		if (Output.TimeToGoal.IsValidIndex(GoalIndex) && Input.Walkable[GoalIndex] && Output.TimeToGoal[GoalIndex] != 0.0f)
		{
			Output.TimeToGoal[GoalIndex] = 0.0f;
			Heap.HeapPush(FOpenCell{GoalIndex, 0.0f});
		}
	}
	while (!Heap.IsEmpty())
	{
		FOpenCell Current;
		Heap.HeapPop(Current, EAllowShrinking::No);
		if (Current.Time != Output.TimeToGoal[Current.Index])
		{
			continue;
		}
		const float CurrentCost = Costs[Current.Index];
		const uint8 Links = NeighborMasks[Current.Index];
		for (int32 Link = 0; Link < NeighborCount; ++Link)
		{
			if ((Links & (1u << Link)) == 0)
			{
				continue;
			}
			const int32 Next = Current.Index + NeighborOffsets[Link];
			const float Candidate = Current.Time + EdgeLengths[Link] * 0.5f * (CurrentCost + Costs[Next]);
			if (Candidate < Output.TimeToGoal[Next])
			{
				Output.TimeToGoal[Next] = Candidate;
				Heap.HeapPush(FOpenCell{Next, Candidate});
			}
		}
	}

	const float InverseCellSize = 1.0f / Input.CellSize;
	for (int32 Index = 0; Index < CellCount; ++Index)
	{
		const float CurrentTime = Output.TimeToGoal[Index];
		if (!FMath::IsFinite(CurrentTime))
		{
			continue;
		}
		if (CurrentTime == 0.0f)
		{
			Output.Direction[Index] = FVector2f(Input.GoalLocation - CellCenter(Input.OriginCell + CellOf(Index, Input.Size), Input.CellSize)).GetSafeNormal();
			continue;
		}
		const uint8 Links = NeighborMasks[Index];
		const auto DownhillSlope = [&](int32 PositiveLink, int32 NegativeLink)
		{
			const float PositiveTime = (Links & (1u << PositiveLink)) != 0
				? Output.TimeToGoal[Index + NeighborOffsets[PositiveLink]] : CurrentTime;
			const float NegativeTime = (Links & (1u << NegativeLink)) != 0
				? Output.TimeToGoal[Index + NeighborOffsets[NegativeLink]] : CurrentTime;
			const float PositiveDrop = FMath::Max(0.0f, CurrentTime - PositiveTime);
			const float NegativeDrop = FMath::Max(0.0f, CurrentTime - NegativeTime);
			return (PositiveDrop >= NegativeDrop ? PositiveDrop : -NegativeDrop) * InverseCellSize;
		};
		const FVector2f Downhill(DownhillSlope(PositiveXLink, NegativeXLink), DownhillSlope(PositiveYLink, NegativeYLink));
		Output.Direction[Index] = Downhill.GetSafeNormal();
		if (!Downhill.IsZero())
		{
			continue;
		}

		float BestTime = UnreachableTime;
		int32 BestLink = INDEX_NONE;
		for (int32 Link = 0; Link < NeighborCount; ++Link)
		{
			if ((Links & (1u << Link)) == 0)
			{
				continue;
			}
			const float NeighborTime = Output.TimeToGoal[Index + NeighborOffsets[Link]];
			if (NeighborTime < BestTime)
			{
				BestTime = NeighborTime;
				BestLink = Link;
			}
		}
		if (BestLink != INDEX_NONE)
		{
			Output.Direction[Index] = FVector2f(NeighborSteps[BestLink].X, NeighborSteps[BestLink].Y).GetSafeNormal();
		}
	}
	for (int32 Index = 0; Index < CellCount; ++Index)
	{
		if (Output.Direction[Index].ContainsNaN() || Output.Direction[Index].IsZero())
		{
			Output.TimeToGoal[Index] = UnreachableTime;
			Output.Direction[Index] = FVector2f::ZeroVector;
		}
	}
}

bool ASMassCrowdGrid::Sample(FIntPoint OriginCell, int32 Size, float CellSize, const TBitArray<>& Walkable,
	TConstArrayView<float> TimeToGoal, TConstArrayView<FVector2f> Direction, const FVector2D& Position,
	FVector2f& OutDirection, float& OutTime)
{
	OutDirection = FVector2f::ZeroVector;
	OutTime = UnreachableTime;
	const FIntPoint From = WorldToCell(Position, CellSize) - OriginCell;
	if (!IsWalkable(Walkable, From, Size))
	{
		return false;
	}

	const FBilinearStencil Stencil = CenteredStencil(Position, OriginCell, CellSize);
	float TotalWeight = 0.0f;
	float TimeSum = 0.0f;
	FVector2f DirectionSum = FVector2f::ZeroVector;
	for (int32 Y = 0; Y < 2; ++Y)
	{
		const double YWeight = Y ? Stencil.YFraction : 1.0 - Stencil.YFraction;
		for (int32 X = 0; X < 2; ++X)
		{
			const double XWeight = X ? Stencil.XFraction : 1.0 - Stencil.XFraction;
			const float Weight = static_cast<float>(XWeight * YWeight);
			const FIntPoint To = Stencil.Lower + FIntPoint(X, Y);
			if (Weight <= 0.0f || !CanStep(Walkable, From, To, Size))
			{
				continue;
			}
			const int32 Index = IndexOf(To, Size);
			if (FMath::IsFinite(TimeToGoal[Index]))
			{
				TimeSum += Weight * TimeToGoal[Index];
				DirectionSum += Weight * Direction[Index];
				TotalWeight += Weight;
			}
		}
	}
	if (TotalWeight <= 0.0f || DirectionSum.SizeSquared() < FMath::Square(0.1f * TotalWeight))
	{
		return false;
	}
	OutDirection = (DirectionSum / TotalWeight).GetSafeNormal();
	OutTime = TimeSum / TotalWeight;
	return true;
}

void ASMassCrowdGrid::AccumulateDensity(FIntPoint OriginCell, int32 Size, float CellSize, const FVector2D& Position,
	float Radius, TArrayView<float> FrameDensity)
{
	if (!IsInside(WorldToCell(Position, CellSize) - OriginCell, Size))
	{
		return;
	}
	const FBilinearStencil Stencil = CenteredStencil(Position, OriginCell, CellSize);
	const double Occupancy = UE_DOUBLE_PI * FMath::Square(Radius / CellSize);
	for (int32 Y = 0; Y < 2; ++Y)
	{
		const double YWeight = Y ? Stencil.YFraction : 1.0 - Stencil.YFraction;
		for (int32 X = 0; X < 2; ++X)
		{
			const FIntPoint Cell = Stencil.Lower + FIntPoint(X, Y);
			if (IsInside(Cell, Size))
			{
				const double XWeight = X ? Stencil.XFraction : 1.0 - Stencil.XFraction;
				FrameDensity[IndexOf(Cell, Size)] += static_cast<float>(XWeight * YWeight * Occupancy);
			}
		}
	}
}

void ASMassCrowdGrid::SmoothDensity(TArrayView<float> Density, TConstArrayView<float> FrameDensity, float DeltaTime,
	float SmoothingSeconds)
{
	check(Density.Num() == FrameDensity.Num());
	const float Alpha = FMath::Clamp(DeltaTime / FMath::Max(SmoothingSeconds, UE_SMALL_NUMBER), 0.0f, 1.0f);
	for (int32 Index = 0; Index < Density.Num(); ++Index)
	{
		Density[Index] = FMath::Lerp(Density[Index], FrameDensity[Index], Alpha);
	}
}
