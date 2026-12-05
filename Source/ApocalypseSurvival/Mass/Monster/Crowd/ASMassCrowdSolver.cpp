#include "Mass/Monster/Crowd/ASMassCrowdSolver.h"

#include "Async/ParallelFor.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"

namespace
{
	constexpr double ObstacleContactMargin = 1.0;
	constexpr double ExcessOverlapAllowance = 0.1;
	constexpr double NearPlayerDistance = 600.0;

	FIntPoint GetCell(const FVector2D& Position, double CellSize)
	{
		return FIntPoint(FMath::FloorToInt32(Position.X / CellSize), FMath::FloorToInt32(Position.Y / CellSize));
	}

	struct FBodyGrid
	{
		explicit FBodyGrid(double InCellSize) : CellSize(InCellSize) {}

		void Add(int32 Index, const FVector2D& Position)
		{
			Cells.FindOrAdd(GetCell(Position, CellSize)).Add(Index);
		}

		template <typename FVisit>
		void ForEachNearby(const FVector2D& Position, double Radius, FVisit Visit) const
		{
			const FVector2D Extent(Radius, Radius);
			const FIntPoint Min = GetCell(Position - Extent, CellSize);
			const FIntPoint Max = GetCell(Position + Extent, CellSize);
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			{
				for (int32 X = Min.X; X <= Max.X; ++X)
				{
					if (const auto* Indices = Cells.Find(FIntPoint(X, Y)))
					{
						for (int32 Index : *Indices)
						{
							Visit(Index);
						}
					}
				}
			}
		}

		double CellSize;
		TMap<FIntPoint, TArray<int32, TInlineAllocator<8>>> Cells;
	};

	void ClipStandingReservations(FASCrowdSolverBody& Body,
		TConstArrayView<ASMassMonsterBodyCollision::FBody> Reservations, const FBodyGrid& Grid, float MaxRadius)
	{
		if (Reservations.IsEmpty() || Body.bPlayer || Body.bStandingReservation)
		{
			return;
		}
		const FVector2D Delta = Body.Position - Body.Start;
		if (Delta.SizeSquared() <= UE_SMALL_NUMBER)
		{
			return;
		}

		const ASMassMonsterBodyCollision::FBody Mover{FVector(Body.Start, Body.Z), Body.Radius, Body.Height};
		double ContactTime = 1.0;
		FVector ContactNormal;
		Grid.ForEachNearby(Body.Start + Delta * 0.5, Delta.Size() * 0.5 + Body.Radius + MaxRadius,
			[&](int32 Index)
		{
			if (ASMassMonsterBodyCollision::FindContact(Mover, FVector(Delta, 0.0), Reservations[Index],
				ContactTime, ContactNormal))
			{
				Body.bBodyContact = true;
			}
		});
		Body.Position = Body.Start + Delta * ContactTime;
	}

	float GetPairRadius(const FASCrowdSolverBody& Body)
	{
		return Body.PairRadius > 0.0f ? Body.PairRadius : Body.Radius;
	}

	bool CanMoveInIteration(const FASCrowdSolverBody& Body, int32 Iteration)
	{
		return !Body.bPlayer && !Body.bObstacleExempt && !Body.bStandingReservation && Iteration < Body.PairIterations;
	}

	bool CanMoveForPair(const FASCrowdSolverBody& Body, const FASCrowdSolverBody& Other, int32 Iteration)
	{
		// Melee-locked monsters hold against free bodies but can split with peers and yield to players.
		return CanMoveInIteration(Body, Iteration)
			&& (!Body.bPairFixed || Other.bPlayer || (Other.bPairFixed && !Other.bObstacleExempt));
	}

	double GetPairWeight(const FASCrowdSolverBody& Body, const FASCrowdSolverBody& Other,
		const UASMassCrowdSettings& Settings, int32 Iteration)
	{
		if (Body.bPairFixed && !Other.bPlayer)
		{
			return 0.5;
		}
		if (!CanMoveForPair(Other, Body, Iteration))
		{
			return 1.0;
		}
		if (Body.bFlow && Other.bFlow)
		{
			const FVector2D AverageFlow = (Body.FlowDirection + Other.FlowDirection) * 0.5;
			const double ForwardGap = FVector2D::DotProduct(Body.Position - Other.Position, AverageFlow);
			const double AheadThreshold = 0.25 * (GetPairRadius(Body) + GetPairRadius(Other));
			if (FMath::Abs(ForwardGap) > AheadThreshold)
			{
				return ForwardGap > 0.0 ? Settings.FrontWeight : 1.0f - Settings.FrontWeight;
			}
		}
		return 0.5;
	}

	bool IsStandingBody(const FASCrowdSolverBody& Body)
	{
		return !Body.bPlayer && !Body.bObstacleExempt && !Body.bStandingReservation
			&& Body.Height > 0.0f && GetPairRadius(Body) > 0.0f;
	}

	bool CanClipStandingMove(const FASCrowdSolverBody& Body, int32 Iteration)
	{
		return IsStandingBody(Body) && !Body.bPairFixed && Iteration < FMath::Max(1, Body.PairIterations);
	}

	bool IsFollowingSameFlow(const FASCrowdSolverBody& Body, const FASCrowdSolverBody& Other)
	{
		if ((!Body.bFlow && !Other.bFlow) || Body.Target != Other.Target)
		{
			return false;
		}
		// Neighbors turning around the same corner can have perpendicular field directions.
		const FVector2D Direction = Body.bFlow ? Body.FlowDirection : (Body.Proposed - Body.Start).GetSafeNormal();
		const FVector2D OtherDirection = Other.bFlow ? Other.FlowDirection : (Other.Proposed - Other.Start).GetSafeNormal();
		return !Direction.IsNearlyZero() && !OtherDirection.IsNearlyZero()
			&& FVector2D::DotProduct(Direction, OtherDirection) >= -UE_KINDA_SMALL_NUMBER;
	}

	float StandingContactFactor(float RadiusFactor, bool bFollowingSameFlow)
	{
		// Leave the existing soft separation room to spread out a moving column. The
		// sweep stops it at the same inner boundary used to count excess overlap.
		const double Compression = bFollowingSameFlow
			? FMath::Min(ExcessOverlapAllowance, static_cast<double>(1.0f - RadiusFactor)) : 0.0;
		return static_cast<float>(FMath::Max(0.0, RadiusFactor - Compression));
	}

	ASMassMonsterBodyCollision::FBody StandingStart(const FASCrowdSolverBody& Body, float RadiusFactor)
	{
		return {FVector(Body.Start, Body.Z), RadiusFactor * GetPairRadius(Body), Body.Height};
	}

	double MaxStandingTravel(TConstArrayView<FASCrowdSolverBody> Bodies)
	{
		double MaxTravel = 0.0;
		for (const FASCrowdSolverBody& Body : Bodies)
		{
			if (IsStandingBody(Body))
			{
				MaxTravel = FMath::Max(MaxTravel, FVector2D::Distance(Body.Start, Body.Position));
			}
		}
		return MaxTravel;
	}

	void ClipStandingPairMoves(TArrayView<FASCrowdSolverBody> Bodies, TConstArrayView<int32> OrderedIndices,
		const FBodyGrid& Starts, float MaxRadius, float RadiusFactor, int32 Iterations, EParallelForFlags ParallelFlags,
		bool bAllowSlide, const TBitArray<>* RecoveredStarts = nullptr, TArray<int32>* LastClipped = nullptr)
	{
		if (RadiusFactor <= 0.0f || Iterations <= 0)
		{
			return;
		}

		const double MaxTravel = MaxStandingTravel(Bodies);
		if (MaxTravel <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}

		TArray<FVector2D> UpdatedPositions;
		UpdatedPositions.SetNumUninitialized(Bodies.Num());
		for (int32 Iteration = 0; Iteration < Iterations; ++Iteration)
		{
			// Read one set of paths per iteration, so a body's turn in the Mass query cannot decide who yields.
			ParallelFor(Bodies.Num(), [&](int32 Index)
			{
				const FASCrowdSolverBody& Body = Bodies[Index];
				FVector2D& Position = UpdatedPositions[Index];
				Position = Body.Position;
				if (!CanClipStandingMove(Body, bAllowSlide ? Iteration : 0) || (RecoveredStarts && (*RecoveredStarts)[Index]))
				{
					return;
				}
				const FVector2D Delta = Body.Position - Body.Start;
				const double Travel = Delta.Size();
				if (Travel <= UE_KINDA_SMALL_NUMBER)
				{
					return;
				}

				const ASMassMonsterBodyCollision::FBody From = StandingStart(Body, RadiusFactor);
				const double SearchRadius = Travel * 0.5 + From.Radius + RadiusFactor * MaxRadius + MaxTravel;
				double StopTime = 1.0;
				Starts.ForEachNearby(Body.Start + Delta * 0.5, SearchRadius, [&](int32 OtherIndex)
				{
					if (OtherIndex == Index)
					{
						return;
					}
					const FASCrowdSolverBody& Other = Bodies[OtherIndex];
					const bool bFollowingSameFlow = IsFollowingSameFlow(Body, Other);
					if (bAllowSlide && bFollowingSameFlow)
					{
						return;
					}
					const FVector2D CurrentDelta = Position - Body.Start;
					const FVector2D OtherDelta = Other.Position - Other.Start;
					const FVector2D RelativeDelta = CurrentDelta - OtherDelta;
					const float ContactFactor = StandingContactFactor(RadiusFactor, bFollowingSameFlow);
					if (ContactFactor <= 0.0f)
					{
						return;
					}
					const ASMassMonsterBodyCollision::FBody Blocker = StandingStart(Other, ContactFactor);
					double ContactTime = 1.0;
					FVector HitNormal;
					if (!ASMassMonsterBodyCollision::FindContact(StandingStart(Body, ContactFactor), FVector(RelativeDelta, 0.0), Blocker,
						ContactTime, HitNormal))
					{
						return;
					}

					const FVector2D Normal(HitNormal);
					const double InwardTravel = -FVector2D::DotProduct(CurrentDelta, Normal);
					if (InwardTravel <= UE_KINDA_SMALL_NUMBER)
					{
						return;
					}
					if (!bAllowSlide)
					{
						StopTime = FMath::Min(StopTime, ContactTime);
						return;
					}

					// Only withhold travel each body contributes toward the contact. A stopped or
					// retreating neighbor should not be pushed farther by another body's move.
					const double OtherInwardTravel = FVector2D::DotProduct(OtherDelta, Normal);
					const double SharedInwardTravel = CanClipStandingMove(Other, Iteration)
						? InwardTravel + FMath::Max(0.0, OtherInwardTravel) : InwardTravel;
					const double RemainingClosingTravel = (InwardTravel + OtherInwardTravel) * (1.0 - ContactTime);
					const double WithheldTravel = FMath::Clamp(
						RemainingClosingTravel * InwardTravel / SharedInwardTravel, 0.0, InwardTravel);
					Position += Normal * WithheldTravel;
				});
				if (!bAllowSlide)
				{
					Position = Body.Start + Delta * StopTime;
				}
			}, ParallelFlags);

			if (LastClipped)
			{
				LastClipped->Reset();
			}
			bool bAnyClipped = false;
			for (int32 Index : OrderedIndices)
			{
				FASCrowdSolverBody& Body = Bodies[Index];
				if (!Body.Position.Equals(UpdatedPositions[Index], UE_KINDA_SMALL_NUMBER))
				{
					Body.Position = UpdatedPositions[Index];
					Body.bBodyContact = true;
					bAnyClipped = true;
					if (LastClipped)
					{
						LastClipped->Add(Index);
					}
				}
			}
			if (!bAnyClipped)
			{
				break;
			}
		}
	}

	void StopUnresolvedStandingMoves(TArrayView<FASCrowdSolverBody> Bodies, TArray<int32>& Pending,
		const FBodyGrid& Starts, float MaxRadius, float RadiusFactor, const TBitArray<>& RecoveredStarts)
	{
		if (Pending.IsEmpty())
		{
			return;
		}

		// A whole touching queue can be longer than the solver's iteration budget. A final
		// stop can affect its neighbors. Start with paths changed on the last parallel pass.
		const double MaxTravel = MaxStandingTravel(Bodies);
		const auto Stop = [&](int32 Index)
		{
			FASCrowdSolverBody& Body = Bodies[Index];
			if (!RecoveredStarts[Index] && CanClipStandingMove(Body, 0)
				&& !Body.Position.Equals(Body.Start, UE_KINDA_SMALL_NUMBER))
			{
				Body.Position = Body.Start;
				Body.bBodyContact = true;
				Pending.Add(Index);
			}
		};
		for (int32 PendingIndex = 0; PendingIndex < Pending.Num(); ++PendingIndex)
		{
			const int32 Index = Pending[PendingIndex];
			const FASCrowdSolverBody& Body = Bodies[Index];
			const ASMassMonsterBodyCollision::FBody From = StandingStart(Body, RadiusFactor);
			const FVector2D Delta = Body.Position - Body.Start;
			const double SearchRadius = Delta.Size() * 0.5 + From.Radius + RadiusFactor * MaxRadius + MaxTravel;
			Starts.ForEachNearby(Body.Start + Delta * 0.5, SearchRadius, [&](int32 OtherIndex)
			{
				if (OtherIndex == Index)
				{
					return;
				}
				const FASCrowdSolverBody& Other = Bodies[OtherIndex];
				const float ContactFactor = StandingContactFactor(RadiusFactor, IsFollowingSameFlow(Body, Other));
				if (ContactFactor <= 0.0f)
				{
					return;
				}
				const ASMassMonsterBodyCollision::FBody Mover = StandingStart(Body, ContactFactor);
				const ASMassMonsterBodyCollision::FBody Blocker = StandingStart(Other, ContactFactor);
				const double Minimum = FMath::Max(0.0, static_cast<double>(Mover.Radius) + Blocker.Radius - UE_KINDA_SMALL_NUMBER);
				if (FVector2D::DistSquared(Body.Start, Other.Start) < FMath::Square(Minimum))
				{
					return;
				}

				const FVector2D CurrentDelta = Body.Position - Body.Start;
				const FVector2D OtherDelta = Other.Position - Other.Start;
				double ContactTime = 1.0;
				FVector HitNormal;
				if (ASMassMonsterBodyCollision::FindContact(Mover, FVector(CurrentDelta - OtherDelta, 0.0),
					Blocker, ContactTime, HitNormal))
				{
					const FVector2D Normal(HitNormal);
					if (FVector2D::DotProduct(CurrentDelta, Normal) < -UE_KINDA_SMALL_NUMBER)
					{
						Stop(Index);
					}
					if (FVector2D::DotProduct(OtherDelta, Normal) > UE_KINDA_SMALL_NUMBER)
					{
						Stop(OtherIndex);
					}
				}
			});
		}
	}

	EASCrowdOverlapPair GetOverlapPair(const FASCrowdSolverBody& Body, const FASCrowdSolverBody& Other)
	{
		if (Other.bPlayer)
		{
			return EASCrowdOverlapPair::MonsterPlayer;
		}
		const bool bBodyFixed = Body.bPairFixed || Body.bObstacleExempt;
		const bool bOtherFixed = Other.bPairFixed || Other.bObstacleExempt;
		if (bBodyFixed != bOtherFixed)
		{
			return EASCrowdOverlapPair::FreeFixed;
		}
		return bBodyFixed ? EASCrowdOverlapPair::FixedFixed : EASCrowdOverlapPair::FreeFree;
	}

	FVector2D GetCoincidentDirection(const FASCrowdSolverBody& Body, const FASCrowdSolverBody& Other)
	{
		const uint64 Low = FMath::Min(Body.StableId, Other.StableId);
		const uint64 High = FMath::Max(Body.StableId, Other.StableId);
		const uint32 Hash = HashCombineFast(GetTypeHash(Low), GetTypeHash(High));
		const double Angle = (Hash % 3600u) * (UE_DOUBLE_TWO_PI / 3600.0);
		const FVector2D Direction(FMath::Cos(Angle), FMath::Sin(Angle));
		return Body.StableId < Other.StableId ? Direction : -Direction;
	}

	FVector2D PushOutOfBox(const FASCrowdSolverBody& Body, const FVector2D& Position,
		const FASCrowdObstacle& Obstacle, double Expansion, const FASCrowdSolverQueries& Queries,
		double PriorityTie, bool& bNoWalkableFace)
	{
		const FVector2D Local(Obstacle.Rotation.UnrotateVector(FVector(Position - Obstacle.Center, 0.0)));
		const FVector2D Extent = Obstacle.BoxHalfExtent + FVector2D(Expansion, Expansion);
		const FVector2D LocalFaces[] = {{-Extent.X, Local.Y}, {Extent.X, Local.Y}, {Local.X, -Extent.Y}, {Local.X, Extent.Y}};

		struct FFace
		{
			FVector2D Position;
			double Distance;
			bool bWalkable;
		};
		TArray<FFace, TInlineAllocator<UE_ARRAY_COUNT(LocalFaces)>> Faces;
		for (const FVector2D& Face : LocalFaces)
		{
			const FVector2D World = Obstacle.Center + FVector2D(Obstacle.Rotation.RotateVector(FVector(Face, 0.0)));
			Faces.Add({World, FVector2D::Distance(Face, Local), !Queries.IsStaticWalkable || Queries.IsStaticWalkable(Body, World)});
		}
		Faces.StableSort([](const FFace& A, const FFace& B) { return A.Distance < B.Distance; });
		const FFace* Nearest = Faces.FindByPredicate([](const FFace& Face) { return Face.bWalkable; });
		if (!Nearest)
		{
			bNoWalkableFace = true;
			return Faces[0].Position;
		}
		if (!Body.bFlow || !Queries.SampleTimeToGoal)
		{
			return Nearest->Position;
		}

		FVector2D BestPosition = Nearest->Position;
		float BestTime = TNumericLimits<float>::Max();
		for (const FFace& Face : Faces)
		{
			if (Face.Distance > Nearest->Distance + PriorityTie)
			{
				break;
			}
			if (Face.bWalkable)
			{
				const TOptional<float> Time = Queries.SampleTimeToGoal(Body, Face.Position);
				if (Time.IsSet() && *Time < BestTime)
				{
					BestTime = *Time;
					BestPosition = Face.Position;
				}
			}
		}
		return BestPosition;
	}

	using FBlockedObstacleFaces = TArray<const FASCrowdObstacle*, TInlineAllocator<4>>;

	void ApplyObstacleConstraints(FASCrowdSolverBody& Body, TConstArrayView<FASCrowdObstacle> Obstacles,
		const FASCrowdSolverQueries& Queries, double Padding, double PriorityTie,
		FBlockedObstacleFaces* OutBlockedFaces = nullptr)
	{
		const double Expansion = Body.Radius + Padding;
		const auto ClipApproach = [&]()
		{
			const double Travel = FVector2D::Distance(Body.Start, Body.Position);
			if (Travel <= UE_DOUBLE_SMALL_NUMBER) return;

			double FirstEntry = 1.0;
			bool bHit = false;
			for (const FASCrowdObstacle& Obstacle : Obstacles)
			{
				double Enter;
				double Exit;
				if (!ASMassCrowdObstacles::Contains(Obstacle, Body.Start, Expansion)
					&& ASMassCrowdObstacles::ClipSegment(Obstacle, Body.Start, Body.Position, Expansion, Enter, Exit))
				{
					FirstEntry = FMath::Min(FirstEntry, Enter);
					bHit = true;
				}
			}
			if (bHit)
			{
				const double Stop = FMath::Max(0.0, FirstEntry - ObstacleContactMargin / Travel);
				Body.Position = FMath::Lerp(Body.Start, Body.Position, Stop);
			}
		};

		// An approach stops at the entrance. A body already within an obstacle may exit through a valid face.
		ClipApproach();
		bool bPushedOut = false;
		for (const FASCrowdObstacle& Obstacle : Obstacles)
		{
			if (!ASMassCrowdObstacles::Contains(Obstacle, Body.Position, Expansion))
			{
				continue;
			}
			bPushedOut = true;
			if (Obstacle.bIsBox)
			{
				bool bNoWalkableFace = false;
				Body.Position = PushOutOfBox(Body, Body.Position, Obstacle, Expansion + ObstacleContactMargin,
					Queries, PriorityTie, bNoWalkableFace);
				if (bNoWalkableFace && OutBlockedFaces)
				{
					OutBlockedFaces->Add(&Obstacle);
				}
			}
			else
			{
				Body.Position += FVector2D(ASMassCrowdObstacles::CalculateCorrection(Obstacle, GetTypeHash(Body.StableId),
					FVector(Body.Position, Body.Z), Body.Radius, static_cast<float>(Padding + ObstacleContactMargin)));
			}
		}

		if (bPushedOut)
		{
			// The exit chosen for one obstacle can lead into another obstacle along this frame's move.
			ClipApproach();
		}
	}

	TOptional<FVector2D> FindValidAxisSlide(const FASCrowdSolverBody& Body,
		TConstArrayView<FASCrowdObstacle> Obstacles, const FASCrowdSolverQueries& Queries, double ObstaclePadding)
	{
		const FVector2D Delta = Body.Position - Body.Start;
		if (FMath::IsNearlyZero(Delta.X) || FMath::IsNearlyZero(Delta.Y))
		{
			// The only nonzero axis was already tested as the full segment.
			return {};
		}
		if (Queries.IsStaticWalkable && !Queries.IsStaticWalkable(Body, Body.Start))
		{
			// Preserve start recovery. Axis tests need a known origin for both static and obstacle checks.
			return {};
		}

		const FVector2D AlongX(Body.Position.X, Body.Start.Y);
		const FVector2D AlongY(Body.Start.X, Body.Position.Y);
		const bool bXFirst = FMath::Abs(Delta.X) >= FMath::Abs(Delta.Y);
		const FVector2D Endpoints[] = { bXFirst ? AlongX : AlongY, bXFirst ? AlongY : AlongX };
		const double Expansion = Body.Radius + ObstaclePadding;
		for (const FVector2D& Endpoint : Endpoints)
		{
			const TOptional<FVector2D> Validated = Queries.ClampStatic(Body, Endpoint);
			if (!Validated.IsSet() || !Validated->Equals(Endpoint) ||
				(Queries.IsStaticWalkable && !Queries.IsStaticWalkable(Body, Endpoint)))
			{
				continue;
			}

			// An axis segment differs from the path cleared by rule A and can hit a different obstacle.
			const bool bHitsObstacle = Obstacles.ContainsByPredicate([&](const FASCrowdObstacle& Obstacle)
			{
				double Enter;
				double Exit;
				return ASMassCrowdObstacles::Contains(Obstacle, Endpoint, Expansion)
					|| (!ASMassCrowdObstacles::Contains(Obstacle, Body.Start, Expansion)
						&& ASMassCrowdObstacles::ClipSegment(Obstacle, Body.Start, Endpoint, Expansion, Enter, Exit));
			});
			if (!bHitsObstacle)
			{
				return Endpoint;
			}
		}
		return {};
	}
}

TOptional<FVector2D> ASMassCrowd::FindWalkableSolverStart(const FVector2D& Start, double CellSize,
	TFunctionRef<bool(const FVector2D&)> IsWalkable)
{
	if (IsWalkable(Start)) return Start;
	CellSize = FMath::Max(1.0, CellSize);
	const FIntPoint Cell = GetCell(Start, CellSize);
	double BestDistance = TNumericLimits<double>::Max();
	TOptional<FVector2D> Origin;
	for (int32 Y = -1; Y <= 1; ++Y)
	{
		for (int32 X = -1; X <= 1; ++X)
		{
			const FVector2D Candidate((Cell.X + X + 0.5) * CellSize, (Cell.Y + Y + 0.5) * CellSize);
			const double Distance = FVector2D::DistSquared(Start, Candidate);
			if (Distance <= FMath::Square(CellSize) && Distance < BestDistance && IsWalkable(Candidate))
			{
				BestDistance = Distance;
				Origin = Candidate;
			}
		}
	}
	return Origin;
}

TOptional<FVector2D> ASMassCrowd::ClampWalkableSegment(const FVector2D& Start, const FVector2D& End, double CellSize,
	TFunctionRef<bool(const FVector2D&)> IsWalkable)
{
	CellSize = FMath::Max(1.0, CellSize);
	const TOptional<FVector2D> Origin = FindWalkableSolverStart(Start, CellSize, IsWalkable);
	if (!Origin.IsSet()) return {};

	const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(*Origin, End) / (CellSize * 0.5)));
	FVector2D LastWalkable = *Origin;
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		FVector2D Probe = FMath::Lerp(*Origin, End, static_cast<double>(Step) / Steps);
		if (!IsWalkable(Probe))
		{
			for (int32 Refinement = 0; Refinement < 4; ++Refinement)
			{
				const FVector2D Middle = (LastWalkable + Probe) * 0.5;
				if (IsWalkable(Middle))
				{
					LastWalkable = Middle;
				}
				else
				{
					Probe = Middle;
				}
			}
			return LastWalkable;
		}
		LastWalkable = Probe;
	}
	return LastWalkable;
}

void ASMassCrowd::SolveBodies(TArrayView<FASCrowdSolverBody> Bodies, TConstArrayView<FASCrowdObstacle> Obstacles,
	const FASCrowdSolverQueries& Queries, const UASMassCrowdSettings& Settings, float DeltaTime, float ObstaclePadding,
	FASCrowdFrameStats& Stats, bool bLimitPairCorrection, TConstArrayView<FVector2D> PlayerLocations,
	TConstArrayView<ASMassMonsterBodyCollision::FBody> StandingReservations)
{
	if (Bodies.IsEmpty())
	{
		return;
	}

	TArray<int32> OrderedIndices;
	OrderedIndices.Reserve(Bodies.Num());
	TArray<FVector2D, TInlineAllocator<4>> SolverPlayerLocations;
	float MaxRadius = 1.0f;
	for (int32 Index = 0; Index < Bodies.Num(); ++Index)
	{
		FASCrowdSolverBody& Body = Bodies[Index];
		Body.Position = Body.bStandingReservation ? Body.Start : Body.Proposed;
		Body.bBodyContact = false;
		Body.bStaticContact = false;
		MaxRadius = FMath::Max3(MaxRadius, Body.Radius, GetPairRadius(Body));
		OrderedIndices.Add(Index);
		if (PlayerLocations.IsEmpty() && Body.bPlayer)
		{
			SolverPlayerLocations.Add(Body.Position);
		}
	}
	if (PlayerLocations.IsEmpty())
	{
		PlayerLocations = TConstArrayView<FVector2D>(SolverPlayerLocations);
	}
	OrderedIndices.Sort([Bodies](int32 Left, int32 Right) { return Bodies[Left].StableId < Bodies[Right].StableId; });
	FBodyGrid Grid(2.0 * MaxRadius);
	FBodyGrid StandingStarts(Grid.CellSize);
	FBodyGrid ReservationGrid(Grid.CellSize);
	float MaxReservationRadius = 0.0f;
	for (int32 Index = 0; Index < StandingReservations.Num(); ++Index)
	{
		const ASMassMonsterBodyCollision::FBody& Reservation = StandingReservations[Index];
		ReservationGrid.Add(Index, FVector2D(Reservation.Base));
		MaxReservationRadius = FMath::Max(MaxReservationRadius, Reservation.Radius);
	}
	Grid.Cells.Reserve(Bodies.Num());
	StandingStarts.Cells.Reserve(Bodies.Num());
	for (int32 Index : OrderedIndices)
	{
		const FASCrowdSolverBody& Body = Bodies[Index];
		if (!Body.bStandingReservation)
		{
			Grid.Add(Index, Body.Proposed);
		}
		if (IsStandingBody(Body))
		{
			StandingStarts.Add(Index, Body.Start);
		}
	}

	struct FCorrection
	{
		FVector2D MonsterDelta = FVector2D::ZeroVector;
		FVector2D PlayerDelta = FVector2D::ZeroVector;
		double MaxMonsterCorrection = 0.0;
		int32 Pairs = 0;
		bool bContact = false;
	};
	TArray<FCorrection> Corrections;
	Corrections.SetNum(Bodies.Num());
	TArray<FVector2D> PairOffsets;
	PairOffsets.Init(FVector2D::ZeroVector, Bodies.Num());
	const float RadiusFactor = 1.0f - FMath::Clamp(Settings.Softness, 0.0f, 1.0f);
	const EParallelForFlags ParallelFlags = IsSolverParallel() ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread;
	double MaxDrift = 0.0;
	// Clip intended passages before pair separation so they do not shift neighbors around the reservation.
	if (!StandingReservations.IsEmpty())
	{
		for (FASCrowdSolverBody& Body : Bodies)
		{
			ClipStandingReservations(Body, StandingReservations, ReservationGrid, MaxReservationRadius);
		}
	}
	ClipStandingPairMoves(Bodies, OrderedIndices, StandingStarts, MaxRadius, RadiusFactor,
		Settings.SolverIterations, ParallelFlags, true);
	for (const FASCrowdSolverBody& Body : Bodies)
	{
		MaxDrift = FMath::Max(MaxDrift, FVector2D::Distance(Body.Position, Body.Proposed));
	}
	for (int32 Iteration = 0; Iteration < Settings.SolverIterations; ++Iteration)
	{
		// Preserve Jacobi semantics: each task reads the same positions and writes one correction slot.
		ParallelFor(Bodies.Num(), [&](int32 Index)
		{
			const FASCrowdSolverBody& Body = Bodies[Index];
			FCorrection& Correction = Corrections[Index];
			Correction = {};
			if (!CanMoveInIteration(Body, Iteration))
			{
				return;
			}
			const float Radius = GetPairRadius(Body);
			Grid.ForEachNearby(Body.Position, RadiusFactor * (Radius + MaxRadius) + MaxDrift, [&](int32 OtherIndex)
			{
				if (OtherIndex == Index)
				{
					return;
				}
				const FASCrowdSolverBody& Other = Bodies[OtherIndex];
				if (!CanMoveForPair(Body, Other, Iteration))
				{
					return;
				}
				const double Minimum = RadiusFactor * (Radius + GetPairRadius(Other));
				const FVector2D Offset = Body.Position - Other.Position;
				const double DistanceSquared = Offset.SizeSquared();
				if (DistanceSquared >= FMath::Square(Minimum))
				{
					return;
				}
			const double InitialOverlapThreshold = FMath::Max(0.0, Minimum - UE_KINDA_SMALL_NUMBER);
			if (IsStandingBody(Body) && IsStandingBody(Other) && (!Body.bPairFixed || !Other.bPairFixed)
				&& !IsFollowingSameFlow(Body, Other)
				&& FVector2D::DistSquared(Body.Start, Other.Start) >= FMath::Square(InitialOverlapThreshold))
			{
				// A previously clear pair with conflicting directions is resolved by clipping
				// its paths, without a backward position kick.
				return;
			}
				const double Distance = FMath::Sqrt(DistanceSquared);
				const FVector2D Direction = Distance > UE_DOUBLE_SMALL_NUMBER ? Offset / Distance : GetCoincidentDirection(Body, Other);
				const double Magnitude = (Minimum - Distance) * GetPairWeight(Body, Other, Settings, Iteration);
				if (Other.bPlayer)
				{
					Correction.PlayerDelta += Direction * Magnitude;
				}
				else
				{
					Correction.MonsterDelta += Direction * Magnitude;
					Correction.MaxMonsterCorrection = FMath::Max(Correction.MaxMonsterCorrection, Magnitude);
				}
				Correction.bContact = true;
				Correction.Pairs += Body.StableId < Other.StableId || !CanMoveForPair(Other, Body, Iteration) ? 1 : 0;
			});
		}, ParallelFlags);

		MaxDrift = 0.0;
		for (int32 Index : OrderedIndices)
		{
			FASCrowdSolverBody& Body = Bodies[Index];
			const FCorrection& Correction = Corrections[Index];
			// Keep the combined direction, with the largest individual contact as the displacement limit.
			const FVector2D MonsterDelta = Correction.MonsterDelta.GetClampedToMaxSize(Correction.MaxMonsterCorrection);
			const FVector2D PairDelta = ((MonsterDelta + Correction.PlayerDelta) * Settings.Relaxation)
				.GetClampedToMaxSize(GetPairRadius(Body) * 0.5);
			Body.Position += PairDelta;
			PairOffsets[Index] += PairDelta;
			Body.bBodyContact |= Correction.bContact;
			Stats.SolverPairs += Correction.Pairs;
			if (!Body.bPlayer && !Body.bObstacleExempt && !Body.bStandingReservation && !Obstacles.IsEmpty())
			{
				ApplyObstacleConstraints(Body, Obstacles, Queries, ObstaclePadding, Settings.PriorityTieCm);
			}
			MaxDrift = FMath::Max(MaxDrift, FVector2D::Distance(Body.Position, Body.Proposed));
		}
	}

	TBitArray<> RecoveredStarts(false, Bodies.Num());
	for (int32 Index : OrderedIndices)
	{
		FASCrowdSolverBody& Body = Bodies[Index];
		if (Body.bStandingReservation)
		{
			continue;
		}
		FBlockedObstacleFaces BlockedFaces;
		FVector2D BeforeStaticClamp = Body.Position;
		if (!Body.bPlayer && !Body.bObstacleExempt)
		{
			// Rule C limits only accumulated pair displacement. Keep the unrestricted obstacle and wall results.
			if (bLimitPairCorrection)
			{
				const double Limit = FMath::Max(GetPairRadius(Body) * 0.5, static_cast<double>(Body.ChaseSpeed) * DeltaTime);
				Body.Position += PairOffsets[Index].GetClampedToMaxSize(Limit) - PairOffsets[Index];
			}
			if (!Obstacles.IsEmpty())
			{
				ApplyObstacleConstraints(Body, Obstacles, Queries, ObstaclePadding, Settings.PriorityTieCm, &BlockedFaces);
			}
			BeforeStaticClamp = Body.Position;
			if (Queries.ClampStatic)
			{
				TOptional<FVector2D> Position = Queries.ClampStatic(Body, Body.Position);
				bool bWalkable = Position.IsSet() && (!Queries.IsStaticWalkable || Queries.IsStaticWalkable(Body, *Position));
				Body.bStaticContact = !bWalkable || !Position->Equals(Body.Position);
				if (Body.bStaticContact && Position.IsSet())
				{
					if (const TOptional<FVector2D> Slide = FindValidAxisSlide(Body, Obstacles, Queries, ObstaclePadding))
					{
						Position = Slide;
						bWalkable = true;
					}
				}
				Stats.NavClamps += Body.bStaticContact ? 1 : 0;
				Stats.StaticViolationAgentFrames += bWalkable ? 0 : 1;
				Body.Position = Position.Get(Body.Start);
			}
		}

		// A correction from another body or a wall must not move an agent into the reserved space.
		ClipStandingReservations(Body, StandingReservations, ReservationGrid, MaxReservationRadius);
		if (Settings.SolverIterations > 0 && CanClipStandingMove(Body, 0)
			&& !Body.Position.Equals(Body.Start, UE_KINDA_SMALL_NUMBER))
		{
			const double Expansion = Body.Radius + ObstaclePadding;
			RecoveredStarts[Index] = (Queries.IsStaticWalkable && !Queries.IsStaticWalkable(Body, Body.Start))
				|| Obstacles.ContainsByPredicate([&](const FASCrowdObstacle& Obstacle)
				{
					return ASMassCrowdObstacles::Contains(Obstacle, Body.Start, Expansion);
				});
		}
		if (Body.bPlayer || !Body.bReportStats)
		{
			continue;
		}
		const double TestExpansion = FMath::Max(0.0, Body.Radius + ObstaclePadding - ObstacleContactMargin);
		bool bUnresolvedOverlap = false;
		for (const FASCrowdObstacle& Obstacle : Obstacles)
		{
			if (ASMassCrowdObstacles::Contains(Obstacle, Body.Position, TestExpansion))
			{
				if (Body.bObstacleExempt)
				{
					++Stats.ExemptInsideObstacleAgentFrames;
					break;
				}
				if (BlockedFaces.Contains(&Obstacle) || (Body.bStaticContact
					&& !ASMassCrowdObstacles::Contains(Obstacle, BeforeStaticClamp, TestExpansion)))
				{
					bUnresolvedOverlap = true;
					continue;
				}
				++Stats.ObstaclePenetrations;
				break;
			}
		}
		Stats.UnresolvedObstacleOverlapAgentFrames += bUnresolvedOverlap ? 1 : 0;
	}
	// Static constraints may stop a neighbor earlier than predicted. Recheck using only
	// prefixes of the validated paths so the final clip cannot generate a new slide into a wall.
	TArray<int32> LastClipped;
	ClipStandingPairMoves(Bodies, OrderedIndices, StandingStarts, MaxRadius, RadiusFactor,
		Settings.SolverIterations, ParallelFlags, false, &RecoveredStarts, &LastClipped);
	StopUnresolvedStandingMoves(Bodies, LastClipped, StandingStarts, MaxRadius, RadiusFactor, RecoveredStarts);
	MaxDrift = 0.0;
	for (const FASCrowdSolverBody& Body : Bodies)
	{
		MaxDrift = FMath::Max(MaxDrift, FVector2D::Distance(Body.Position, Body.Proposed));
	}
	const double ExcessOverlapScale = FMath::Max(0.0, RadiusFactor - ExcessOverlapAllowance);
	for (int32 Index : OrderedIndices)
	{
		const FASCrowdSolverBody& Body = Bodies[Index];
		if (Body.bPlayer || Body.bStandingReservation || !Body.bReportStats)
		{
			continue;
		}
		float MaxOverlap = 0.0f;
		uint32 ExcessPairs = 0;
		const float PairRadius = GetPairRadius(Body);
		Grid.ForEachNearby(Body.Position, FMath::Max(Body.Radius, PairRadius) + MaxRadius + MaxDrift, [&](int32 OtherIndex)
		{
			if (OtherIndex == Index)
			{
				return;
			}
			const FASCrowdSolverBody& Other = Bodies[OtherIndex];
			const double Distance = FVector2D::Distance(Body.Position, Other.Position);
			const double RawRadiusSum = Body.Radius + Other.Radius;
			if (RawRadiusSum > UE_DOUBLE_SMALL_NUMBER)
			{
				MaxOverlap = FMath::Max(MaxOverlap, static_cast<float>(1.0 - Distance / RawRadiusSum));
			}
			// The allowance and the solver's minimum separation both use the effective pair radii.
			const double EffectiveRadiusSum = PairRadius + GetPairRadius(Other);
			if (Distance < ExcessOverlapScale * EffectiveRadiusSum)
			{
				ExcessPairs |= 1u << static_cast<uint32>(GetOverlapPair(Body, Other));
			}
		});
		Stats.MaxOverlapFraction = FMath::Max(Stats.MaxOverlapFraction, MaxOverlap);
		if (ExcessPairs == 0)
		{
			continue;
		}

		const bool bNearPlayer = PlayerLocations.ContainsByPredicate([&Body](const FVector2D& Location)
		{
			return FVector2D::DistSquared(Location, Body.Position) <= FMath::Square(NearPlayerDistance);
		});
		FASCrowdOverlapStats& Overlap = Stats.ExcessOverlap;
		Overlap.AgentSeconds += DeltaTime;
		double& RangeAgentSeconds = bNearPlayer ? Overlap.NearPlayerAgentSeconds : Overlap.FarFromPlayersAgentSeconds;
		RangeAgentSeconds += DeltaTime;
		double* AgentSecondsByPair = bNearPlayer ? Overlap.NearByPair : Overlap.FarByPair;
		for (int32 Pair = 0; Pair < FASCrowdOverlapStats::PairCount; ++Pair)
		{
			if ((ExcessPairs & (1u << Pair)) != 0)
			{
				AgentSecondsByPair[Pair] += DeltaTime;
			}
		}
	}
}
