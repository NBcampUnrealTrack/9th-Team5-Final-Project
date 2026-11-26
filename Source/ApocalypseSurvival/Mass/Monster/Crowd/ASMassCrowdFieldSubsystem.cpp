#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Characters/ASCharacterBase.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"
#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Tasks/Task.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassCrowdFieldSubsystem)

CSV_DEFINE_STAT_GLOBAL(ASMassCrowdTileBake);

namespace
{
	int32 FloorDivide(int32 Value, int32 Divisor)
	{
		return Value / Divisor - (Value % Divisor < 0 ? 1 : 0);
	}

	FIntPoint CellToTile(FIntPoint Cell)
	{
		return FIntPoint(FloorDivide(Cell.X, ASMassCrowd::CacheTileSize), FloorDivide(Cell.Y, ASMassCrowd::CacheTileSize));
	}

	int32 CellIndex(const FASCrowdFieldWindow& Window, FIntPoint Cell)
	{
		const FIntPoint Local = Cell - Window.OriginCell;
		return Local.X >= 0 && Local.Y >= 0 && Local.X < Window.Size && Local.Y < Window.Size
			? Local.Y * Window.Size + Local.X : INDEX_NONE;
	}

	FBox2D WindowBounds(const FASCrowdFieldWindow& Window, float CellSize)
	{
		const FVector2D Min(Window.OriginCell.X * static_cast<double>(CellSize),
			Window.OriginCell.Y * static_cast<double>(CellSize));
		return FBox2D(Min, Min + FVector2D(Window.Size * CellSize));
	}

	bool TargetLess(FASTargetHandle A, FASTargetHandle B)
	{
		return A.Id == B.Id ? A.Generation < B.Generation : A.Id < B.Id;
	}

	struct FBuildRequest
	{
		FASCrowdField Field;
		FASCrowdGridBuildInput Grid;
		TArray<FASCrowdObstacle> CrossingObstacles;
		TOptional<FASCrowdObstacle> GoalObstacle;
		FVector2D TargetPosition;
		float BarricadeCrossCostSeconds = 0.0f;
		float GoalRadiusCm = 0.0f;
		double ScheduledAtSeconds = 0.0;
	};

	struct FBuildResult
	{
		TSharedPtr<const FASCrowdField> Field;
		double ScheduledAtSeconds = 0.0;
		double WorkMs = 0.0;
	};

	bool IsObservingFields()
	{
#if CSV_PROFILER
		static const bool bRequested = FParse::Param(FCommandLine::Get(), TEXT("ASMassCrowdObserveFields"));
		return bRequested && FCsvProfiler::IsCapturing();
#else
		return false;
#endif
	}

	void RecordObservedBuild(const FBuildResult& Result, bool bPublished)
	{
#if CSV_PROFILER
		// Include discarded work in the worker budget without treating it as a published Field.
		const FASTargetHandle Handle = Result.Field->Target;
		FCsvProfiler::RecordEventfNoLog(CSV_CATEGORY_INDEX_GLOBAL, TEXT("ASMassFieldBuild|%d|%d|%.6f|%d"),
			Handle.Id, Handle.Generation, Result.WorkMs, bPublished ? 1 : 0);
#endif
	}

	FBuildResult BuildField(FBuildRequest Request)
	{
		const double StartedAt = FPlatformTime::Seconds();
		FASCrowdField& Field = Request.Field;
		FASCrowdGridBuildInput& Grid = Request.Grid;
		for (const FASCrowdObstacle& Shape : Request.CrossingObstacles)
		{
			ASMassCrowdGrid::AddObstacleCrossingCost(Grid, Shape.Center, Shape.BoxHalfExtent,
				Shape.YawRadians, Shape.Radius, Shape.bIsBox, Request.BarricadeCrossCostSeconds);
		}
		if (Request.GoalObstacle.IsSet())
		{
			const FASCrowdObstacle& GoalObstacle = Request.GoalObstacle.GetValue();
			ASMassCrowdGrid::SelectObstacleGoalCells(Grid, GoalObstacle.Center, GoalObstacle.BoxHalfExtent,
				GoalObstacle.YawRadians, GoalObstacle.Radius, GoalObstacle.bIsBox, Request.GoalRadiusCm);
			Grid.GoalLocation = Request.TargetPosition;
		}
		else
		{
			ASMassCrowdGrid::SelectGoalCells(Grid, Request.TargetPosition, Request.GoalRadiusCm);
		}

		FASCrowdGridBuildOutput Output;
		ASMassCrowdGrid::Build(Grid, Output);
		Field.Walkable = MoveTemp(Grid.Walkable);
		Field.TimeToGoal = MoveTemp(Output.TimeToGoal);
		Field.Direction = MoveTemp(Output.Direction);
		Field.BuiltAtSeconds = FPlatformTime::Seconds();
		const double WorkMs = (Field.BuiltAtSeconds - StartedAt) * 1000.0;
		return { MakeShared<FASCrowdField>(MoveTemp(Field)), Request.ScheduledAtSeconds, WorkMs };
	}

	struct FTargetField
	{
		FASCrowdFieldWindow Window;
		TSharedPtr<const FASCrowdField> Published;
		UE::Tasks::TTask<FBuildResult> Task;
		TArray<float> SmoothedDensity;
		TArray<float> FrameDensity;
		FVector TargetLocation = FVector::ZeroVector;
		FVector ProjectionSourceLocation = FVector::ZeroVector;
		FVector2D LastBuildPosition = FVector2D::ZeroVector;
		double LastChaserAtSeconds = 0.0;
		double LastBuildStartedAtSeconds = 0.0;
		bool bHasProjectedLocation = false;
		bool bBuildRequested = true;
	};

	struct FTile
	{
		FASCrowdNavTile Data;
		double StaleAtSeconds = 0.0;
	};
}

struct FASCrowdFieldRuntime
{
	TMap<FASTargetHandle, FTargetField> Fields;
	TMap<FASTargetHandle, UE::Tasks::TTask<FBuildResult>> RetiringTasks;
	TMap<FIntPoint, FTile> Tiles;
	TMap<FASTargetHandle, FASCrowdObstacle> ActiveObstacles;
	TArray<FASCrowdObstacle> SolverObstacles;
	TArray<FIntPoint> ValidationTiles;
	TWeakObjectPtr<UNavigationSystemV1> NavigationSystem;
	TWeakObjectPtr<const ARecastNavMesh> NavMesh;
	TOptional<double> PlaneZ;
	int32 NextValidationTile = 0;
	double LastValidationAtSeconds = 0.0;
	double NavigationEventAtSeconds = 0.0;
	bool bValidationRequested = true;
	TSet<FASTargetHandle> OffPlaneTargets;

	void PublishCompleted(FASCrowdFrameStats& Stats, bool bObserveFields)
	{
		for (auto It = RetiringTasks.CreateIterator(); It; ++It)
		{
			if (It.Value().IsCompleted())
			{
				const FBuildResult& Result = It.Value().GetResult();
				Stats.FieldBuildMs.Add(Result.WorkMs);
				if (bObserveFields)
				{
					RecordObservedBuild(Result, false);
				}
				It.RemoveCurrent();
			}
		}
		for (auto& Entry : Fields)
		{
			FTargetField& State = Entry.Value;
			if (!State.Task.IsValid() || !State.Task.IsCompleted())
			{
				continue;
			}
			const FBuildResult& Result = State.Task.GetResult();
			Stats.FieldBuildMs.Add(Result.WorkMs);
			const bool bCurrentWindow = Result.Field->Window == State.Window;
			if (bCurrentWindow)
			{
				State.Published = Result.Field;
				Stats.FieldSwapLatencySeconds.Add(FPlatformTime::Seconds() - Result.ScheduledAtSeconds);
			}
			if (bObserveFields)
			{
				RecordObservedBuild(Result, bCurrentWindow);
			}
			State.Task = {};
		}
	}

	void RecordObservedPlayerFields(const UWorld& World, const UASMonsterTargetSubsystem& Targets,
		TConstArrayView<FASCrowdAgentSample> Agents) const
	{
#if CSV_PROFILER
		for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Controller = It->Get();
			const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
			if (!Pawn)
			{
				continue;
			}

			const FASTargetHandle Handle = Targets.FindTargetForActor(Pawn);
			const FTargetField* Field = Fields.Find(Handle);
			// Count this frame's melee chasers, including players whose Field is still pending.
			int32 Chasers = 0;
			if (Handle.IsValid())
			{
				for (const FASCrowdAgentSample& Agent : Agents)
				{
					Chasers += Agent.ChaseTarget == Handle ? 1 : 0;
				}
			}
			FCsvProfiler::RecordEventfNoLog(CSV_CATEGORY_INDEX_GLOBAL, TEXT("ASMassPlayerField|%s|%d|%d|%d|%d"),
				*Pawn->GetName(), Handle.Id, Handle.Generation, Field && Field->Published.IsValid() ? 1 : 0, Chasers);
		}
#endif
	}

	void QueueFieldsForBounds(const FBox2D& Bounds, float CellSize)
	{
		for (auto& Entry : Fields)
		{
			FTargetField& State = Entry.Value;
			if (WindowBounds(State.Window, CellSize).Intersect(Bounds))
			{
				State.bBuildRequested = true;
			}
		}
	}

	void UpdateObstacleSnapshot(const UASMonsterTargetSubsystem& Targets)
	{
		TArray<FASTargetSnapshot> Snapshots;
		Targets.GetTargetsWithCapabilities(EASMonsterTargetCapability::BlockingTarget, Snapshots);
		ActiveObstacles.Reset();
		for (const FASTargetSnapshot& Snapshot : Snapshots)
		{
			FASCrowdObstacle Shape;
			if (UASMassMonsterActorSeparationProcessor::TryMakeObstacle(Snapshot, Shape))
			{
				ActiveObstacles.Add(Snapshot.Handle, Shape);
			}
		}

		TArray<FASTargetHandle, TInlineAllocator<16>> Handles;
		for (const auto& Entry : ActiveObstacles)
		{
			Handles.Add(Entry.Key);
		}
		Handles.Sort(TargetLess);
		SolverObstacles.Reset(Handles.Num());
		for (const FASTargetHandle Handle : Handles)
		{
			SolverObstacles.Add(ActiveObstacles.FindChecked(Handle));
		}
	}

	void SelectFields(UWorld& World, const ARecastNavMesh& Mesh, const UASMonsterTargetSubsystem& Targets,
		const UASMassCrowdSettings& Settings, TConstArrayView<FASCrowdAgentSample> Agents, double Now)
	{
		TMap<FASTargetHandle, int32> Chasers;
		for (const FASCrowdAgentSample& Agent : Agents)
		{
			if (Agent.ChaseTarget.IsValid())
			{
				++Chasers.FindOrAdd(Agent.ChaseTarget);
			}
		}
		for (const auto& Entry : Fields)
		{
			if (Now - Entry.Value.LastChaserAtSeconds < Settings.FieldIdleSeconds)
			{
				Chasers.FindOrAdd(Entry.Key);
			}
		}

		struct FCandidate
		{
			FASTargetHandle Handle;
			FVector Location;
			int32 Count = 0;
			bool bPlayer = false;
		};
		TArray<FCandidate> Candidates;
		for (const auto& Entry : Chasers)
		{
			FASTargetSnapshot Target;
			if (!Targets.ResolveTarget(Entry.Key, Target) || !Target.bAlive)
			{
				continue;
			}
			const AASCharacterBase* Character = Cast<AASCharacterBase>(Target.Actor.Get());
			const bool bPlayer = Character && Character->IsPlayerControlled();
			if (bPlayer || Entry.Value == 0 || Entry.Value >= Settings.NonPlayerFieldMinChasers)
			{
				Candidates.Add({ Entry.Key, Target.Location, Entry.Value, bPlayer });
			}
		}
		Candidates.Sort([](const FCandidate& A, const FCandidate& B)
		{
			if ((A.Count > 0) != (B.Count > 0))
			{
				return A.Count > 0;
			}
			if (A.bPlayer != B.bPlayer)
			{
				return A.bPlayer;
			}
			return A.Count == B.Count ? TargetLess(A.Handle, B.Handle) : A.Count > B.Count;
		});

		if (!PlaneZ.IsSet() && Settings.bOverridePlaneZ)
		{
			PlaneZ = Settings.PlaneZOverride;
			UE_LOG(LogApocalypseSurvival, Log, TEXT("[MassCrowd] PlaneZ=%.2f (override)"), PlaneZ.GetValue());
		}

		TSet<FASTargetHandle> Selected;
		for (const FCandidate& Candidate : Candidates)
		{
			if (Selected.Num() >= Settings.MaxActiveFields)
			{
				break;
			}

			FTargetField* Existing = Fields.Find(Candidate.Handle);
			const FVector& Location = Candidate.Location;
			const bool bNeedsProjection = !Existing || !Existing->bHasProjectedLocation ||
				FVector::DistSquared2D(Location, Existing->ProjectionSourceLocation) >= FMath::Square(Settings.TargetRebuildDistanceCm) ||
				FMath::Abs(Location.Z - Existing->ProjectionSourceLocation.Z) >= Settings.PlaneToleranceCm * 0.5;
			if (bNeedsProjection)
			{
				float MinimumXYExtent = 0.0f;
				if (const FASCrowdObstacle* Obstacle = ActiveObstacles.Find(Candidate.Handle))
				{
					const FBox2D Bounds = ASMassCrowdObstacles::GetBounds(*Obstacle);
					const FVector2D Extent = Bounds.GetExtent();
					MinimumXYExtent = static_cast<float>(FMath::Max(Extent.X, Extent.Y));
				}
				FVector Projected;
				if (!ASMassCrowdNavMeshBaker::ProjectToNavMesh(World, Mesh, Location, Projected, MinimumXYExtent))
				{
					if (Existing)
					{
						// Keep the last publishable window while navigation is temporarily unavailable.
						Selected.Add(Candidate.Handle);
						Existing->LastChaserAtSeconds = Candidate.Count > 0 ? Now : Existing->LastChaserAtSeconds;
					}
					continue;
				}
				if (!PlaneZ.IsSet())
				{
					PlaneZ = Projected.Z;
					UE_LOG(LogApocalypseSurvival, Log, TEXT("[MassCrowd] PlaneZ=%.2f (NavMesh)"), PlaneZ.GetValue());
				}
				if (FMath::Abs(Projected.Z - PlaneZ.GetValue()) > Settings.PlaneToleranceCm)
				{
					if (!OffPlaneTargets.Contains(Candidate.Handle))
					{
						UE_LOG(LogApocalypseSurvival, Warning,
							TEXT("[MassCrowd] Target %d:%d projects to Z=%.2f outside PlaneZ=%.2f +/- %.2f"),
							Candidate.Handle.Id, Candidate.Handle.Generation, Projected.Z, PlaneZ.GetValue(), Settings.PlaneToleranceCm);
						OffPlaneTargets.Add(Candidate.Handle);
					}
					continue;
				}
				OffPlaneTargets.Remove(Candidate.Handle);
			}

			Selected.Add(Candidate.Handle);
			FTargetField& State = Fields.FindOrAdd(Candidate.Handle);
			if (bNeedsProjection)
			{
				State.ProjectionSourceLocation = Location;
				State.bHasProjectedLocation = true;
			}
			State.TargetLocation = Location;
			if (Candidate.Count > 0)
			{
				State.LastChaserAtSeconds = Now;
			}

			if (State.Window.Size == 0 || FVector2D::DistSquared(WindowBounds(State.Window, Settings.CellSize).GetCenter(),
				FVector2D(Location)) > FMath::Square(Settings.RecenterDistanceCm))
			{
				const int32 Size = Settings.FieldWindowCells;
				const FIntPoint Center = ASMassCrowdGrid::WorldToCell(FVector2D(Location), Settings.CellSize);
				State.Window = { Center - FIntPoint(Size / 2, Size / 2), Size };
				State.SmoothedDensity.Init(0.0f, Size * Size);
				State.FrameDensity.Init(0.0f, Size * Size);
				State.bBuildRequested = true;
			}
		}

		for (auto It = Fields.CreateIterator(); It; ++It)
		{
			if (!Selected.Contains(It.Key()))
			{
				if (It.Value().Task.IsValid())
				{
					RetiringTasks.Add(It.Key(), MoveTemp(It.Value().Task));
				}
				It.RemoveCurrent();
			}
		}
		for (auto It = OffPlaneTargets.CreateIterator(); It; ++It)
		{
			if (!Chasers.Contains(*It))
			{
				It.RemoveCurrent();
			}
		}
	}

	void UpdateTiles(const ARecastNavMesh& Mesh, const UASMassCrowdSettings& Settings, double Now,
		FASCrowdFrameStats& Stats)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ASMassCrowdTileBake);
		CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassCrowdTileBake);
		const double Deadline = FPlatformTime::Seconds() + Settings.TileBakeBudgetMs * 0.001;
		if (NextValidationTile == ValidationTiles.Num() &&
			(bValidationRequested || Now - LastValidationAtSeconds >= Settings.TileValidateIntervalSeconds))
		{
			Tiles.GenerateKeyArray(ValidationTiles);
			NextValidationTile = 0;
			LastValidationAtSeconds = Now;
			bValidationRequested = false;
		}

		const auto BakeTile = [&](FIntPoint Key)
		{
			FTile* Cached = Tiles.Find(Key);
			FASCrowdNavTile Result;
			Result.Version = Cached ? Cached->Data.Version : 0;
			if (!ASMassCrowdNavMeshBaker::BakeTile(Mesh, Key, Settings.CellSize, PlaneZ.GetValue(),
				Settings.PlaneToleranceCm, Result))
			{
				return false;
			}

			if (Cached)
			{
				++Stats.Rebakes;
				Stats.TileRebakeLatencySeconds.Add(Now - Cached->StaleAtSeconds);
			}
			Stats.OffPlanePolysSkipped += Result.OffPlanePolysSkipped;
			FTile& Tile = Tiles.FindOrAdd(Key);
			Tile.Data = MoveTemp(Result);
			Tile.StaleAtSeconds = 0.0;
			QueueFieldsForBounds(WindowBounds({ Key * ASMassCrowd::CacheTileSize, ASMassCrowd::CacheTileSize }, Settings.CellSize),
				Settings.CellSize);
			return true;
		};

		struct FTilePriority
		{
			FIntPoint Tile;
			double DistanceSquared = 0.0;
		};
		const auto SortByDistance = [](const FTilePriority& A, const FTilePriority& B)
		{
			if (A.DistanceSquared != B.DistanceSquared)
			{
				return A.DistanceSquared < B.DistanceSquared;
			}
			return A.Tile.X == B.Tile.X ? A.Tile.Y < B.Tile.Y : A.Tile.X < B.Tile.X;
		};
		const auto DistanceToTarget = [&](FIntPoint Tile, const FTargetField& Field)
		{
			return FVector2D::DistSquared(
				WindowBounds({ Tile * ASMassCrowd::CacheTileSize, ASMassCrowd::CacheTileSize }, Settings.CellSize).GetCenter(),
				FVector2D(Field.TargetLocation));
		};

		TMap<FIntPoint, double> MissingDistances;
		for (const auto& Entry : Fields)
		{
			const auto& State = Entry.Value;
			const FIntPoint TileMin = CellToTile(State.Window.OriginCell);
			const FIntPoint TileMax = CellToTile(State.Window.OriginCell + FIntPoint(State.Window.Size - 1, State.Window.Size - 1));
			for (int32 Y = TileMin.Y; Y <= TileMax.Y; ++Y)
			{
				for (int32 X = TileMin.X; X <= TileMax.X; ++X)
				{
					const FIntPoint Tile(X, Y);
					if (!Tiles.Contains(Tile))
					{
						const double Distance = DistanceToTarget(Tile, State);
						double& Current = MissingDistances.FindOrAdd(Tile, Distance);
						Current = FMath::Min(Current, Distance);
					}
				}
			}
		}
		TArray<FTilePriority> Missing;
		Missing.Reserve(MissingDistances.Num());
		for (const auto& Entry : MissingDistances)
		{
			Missing.Add({ Entry.Key, Entry.Value });
		}
		Missing.Sort(SortByDistance);
		for (const auto& Entry : Missing)
		{
			if (FPlatformTime::Seconds() >= Deadline || !BakeTile(Entry.Tile))
			{
				break;
			}
		}

		while (NextValidationTile < ValidationTiles.Num() && FPlatformTime::Seconds() < Deadline)
		{
			FTile* Tile = Tiles.Find(ValidationTiles[NextValidationTile++]);
			if (Tile && !Tile->Data.bStale)
			{
				++Stats.TileValidations;
				if (ASMassCrowdNavMeshBaker::HasChangedRefs(Mesh, Tile->Data))
				{
					Tile->Data.bStale = true;
					Tile->StaleAtSeconds = NavigationEventAtSeconds > 0.0 ? NavigationEventAtSeconds : Now;
				}
			}
		}
		if (NextValidationTile == ValidationTiles.Num())
		{
			NavigationEventAtSeconds = bValidationRequested ? NavigationEventAtSeconds : 0.0;
		}

		TArray<FTilePriority> Stale;
		for (const auto& Entry : Tiles)
		{
			if (!Entry.Value.Data.bStale)
			{
				continue;
			}
			double Distance = TNumericLimits<double>::Max();
			for (const auto& Field : Fields)
			{
				Distance = FMath::Min(Distance, DistanceToTarget(Entry.Key, Field.Value));
			}
			Stale.Add({ Entry.Key, Distance });
		}
		Stale.Sort(SortByDistance);
		for (const auto& Entry : Stale)
		{
			if (FPlatformTime::Seconds() >= Deadline || !BakeTile(Entry.Tile))
			{
				break;
			}
		}
		for (const auto& Entry : Stale)
		{
			const FTile& Tile = Tiles.FindChecked(Entry.Tile);
			if (Tile.Data.bStale)
			{
				++Stats.StaleTiles;
				Stats.StaleTileSeconds = FMath::Max(Stats.StaleTileSeconds, static_cast<float>(Now - Tile.StaleAtSeconds));
			}
		}
	}

	bool CopyWalkable(const FASCrowdFieldWindow& Window, FASCrowdField& Field, FASCrowdGridBuildInput& Input) const
	{
		const FIntPoint MaxCell = Window.OriginCell + FIntPoint(Window.Size - 1, Window.Size - 1);
		const FIntPoint MinTile = CellToTile(Window.OriginCell);
		const FIntPoint MaxTile = CellToTile(MaxCell);
		for (int32 Y = MinTile.Y; Y <= MaxTile.Y; ++Y)
		{
			for (int32 X = MinTile.X; X <= MaxTile.X; ++X)
			{
				if (!Tiles.Contains(FIntPoint(X, Y)))
				{
					return false;
				}
			}
		}

		Input.Walkable.Init(false, Window.Size * Window.Size);
		for (int32 Y = MinTile.Y; Y <= MaxTile.Y; ++Y)
		{
			for (int32 X = MinTile.X; X <= MaxTile.X; ++X)
			{
				const FIntPoint TileKey(X, Y);
				const FASCrowdNavTile& Tile = Tiles.FindChecked(TileKey).Data;
				Field.TileVersionsUsed.Add(TileKey, Tile.Version);
				const FIntPoint TileOrigin = TileKey * ASMassCrowd::CacheTileSize;
				const FIntPoint Start = TileOrigin.ComponentMax(Window.OriginCell);
				const FIntPoint End = (TileOrigin + FIntPoint(ASMassCrowd::CacheTileSize - 1,
					ASMassCrowd::CacheTileSize - 1)).ComponentMin(MaxCell);
				for (int32 Row = Start.Y; Row <= End.Y; ++Row)
				{
					const int32 TileIndex = (Row - TileOrigin.Y) * ASMassCrowd::CacheTileSize + Start.X - TileOrigin.X;
					const int32 WindowIndex = CellIndex(Window, FIntPoint(Start.X, Row));
					Input.Walkable.SetRangeFromRange(WindowIndex, End.X - Start.X + 1, Tile.Walkable, TileIndex);
				}
			}
		}
		return true;
	}

	void UpdateDensityAndSchedule(const UASMassCrowdSettings& Settings, TConstArrayView<FASCrowdAgentSample> Agents,
		float DeltaTime, double Now, FASCrowdFrameStats& Stats)
	{
		for (auto& Entry : Fields)
		{
			FTargetField& State = Entry.Value;
			const FASCrowdFieldWindow& Window = State.Window;
			FMemory::Memzero(State.FrameDensity.GetData(), State.FrameDensity.Num() * sizeof(float));
			for (const FASCrowdAgentSample& Agent : Agents)
			{
				ASMassCrowdGrid::AccumulateDensity(Window.OriginCell, Window.Size, Settings.CellSize, Agent.Position,
					Agent.Radius, State.FrameDensity);
			}
			ASMassCrowdGrid::SmoothDensity(State.SmoothedDensity, State.FrameDensity, DeltaTime, Settings.DensitySmoothingSeconds);
			for (float Value : State.SmoothedDensity)
			{
				Stats.MaxDensity = FMath::Max(Stats.MaxDensity, Value);
			}

			const FVector2D TargetPosition(State.TargetLocation);
			State.bBuildRequested |= Now - State.LastBuildStartedAtSeconds >= Settings.RebuildIntervalSeconds ||
				FVector2D::DistSquared(TargetPosition, State.LastBuildPosition) >= FMath::Square(Settings.TargetRebuildDistanceCm);
			if (State.Published)
			{
				++Stats.ActiveFields;
			}
			if (!State.bBuildRequested || State.Task.IsValid() || RetiringTasks.Contains(Entry.Key) ||
				CellIndex(Window, ASMassCrowdGrid::WorldToCell(TargetPosition, Settings.CellSize)) == INDEX_NONE)
			{
				continue;
			}

			FBuildRequest Request;
			FASCrowdField& Field = Request.Field;
			Field.Target = Entry.Key;
			Field.Window = Window;
			if (!CopyWalkable(Window, Field, Request.Grid))
			{
				continue;
			}
			Request.TargetPosition = TargetPosition;
			Request.GoalRadiusCm = Settings.GoalRadiusCm;
			Request.BarricadeCrossCostSeconds = Settings.BarricadeCrossCostSeconds;
			if (const FASCrowdObstacle* GoalObstacle = ActiveObstacles.Find(Entry.Key))
			{
				Request.GoalObstacle = *GoalObstacle;
			}
			const FBox2D Bounds = WindowBounds(Window, Settings.CellSize);
			for (const auto& Obstacle : ActiveObstacles)
			{
				if (Obstacle.Key != Entry.Key && Bounds.Intersect(ASMassCrowdObstacles::GetBounds(Obstacle.Value)))
				{
					Request.CrossingObstacles.Add(Obstacle.Value);
				}
			}
			Request.Grid.OriginCell = Window.OriginCell;
			Request.Grid.Size = Window.Size;
			Request.Grid.CellSize = Settings.CellSize;
			Request.Grid.FreeFlowDensity = Settings.FreeFlowDensity;
			Request.Grid.JamDensity = Settings.JamDensity;
			Request.Grid.MinSpeedFactor = Settings.MinSpeedFactor;
			Request.Grid.ReferenceSpeed = Settings.ReferenceSpeed;
			Request.Grid.WallCostSeconds = Settings.WallCostSeconds;
			Request.Grid.WallClearanceCm = Settings.WallClearanceCm;
			Request.Grid.Density = State.SmoothedDensity;

			State.LastBuildStartedAtSeconds = Now;
			State.LastBuildPosition = TargetPosition;
			State.bBuildRequested = false;
			Request.ScheduledAtSeconds = FPlatformTime::Seconds();
			State.Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Request = MoveTemp(Request)]() mutable
			{
				return BuildField(MoveTemp(Request));
			});
		}
	}

#if ENABLE_DRAW_DEBUG
	void DrawDebug(UWorld& World, const UASMassCrowdSettings& Settings, int32 Mode) const
	{
		constexpr FColor WalkableColor(34, 155, 81);
		constexpr FColor StaleColor(210, 52, 232);
		TArray<FVector2D, TInlineAllocator<3>> Centers;
		if (const TOptional<FVector2D> Center = ASMassCrowd::GetDebugCenter())
		{
			Centers.Add(Center.GetValue());
		}
		else
		{
			for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
			{
				const APlayerController* Controller = It->Get();
				if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr)
				{
					Centers.Emplace(Pawn->GetActorLocation());
				}
			}
		}
		const double RadiusSquared = FMath::Square(static_cast<double>(ASMassCrowd::GetDebugRadius()));
		const auto IsWithinDebugRange = [&](const FVector2D& Position)
		{
			return Centers.ContainsByPredicate([&](const FVector2D& Center)
			{
				return FVector2D::DistSquared(Position, Center) <= RadiusSquared;
			});
		};
		const double Z = PlaneZ.GetValue() + 15.0;
		for (const auto& Entry : Fields)
		{
			const FTargetField& State = Entry.Value;
			const FASCrowdField* Field = State.Published.Get();
			if (!Field)
			{
				continue;
			}
			const FASCrowdFieldWindow& Window = Mode == 2 ? State.Window : Field->Window;
			for (int32 Y = 0; Y < Window.Size; Y += 2)
			{
				for (int32 X = 0; X < Window.Size; X += 2)
				{
					const FVector2D Center = ASMassCrowdGrid::CellCenter(Window.OriginCell + FIntPoint(X, Y), Settings.CellSize);
					if (!IsWithinDebugRange(Center))
					{
						continue;
					}
					const int32 Index = Y * Window.Size + X;
					const FVector Position(Center, Z);
					if (Mode == 1 && !Field->Direction[Index].IsNearlyZero())
					{
						const FVector2f Direction = Field->Direction[Index] * (Settings.CellSize * 0.8f);
						DrawDebugDirectionalArrow(&World, Position, Position + FVector(Direction.X, Direction.Y, 0.0),
							10.0f, FColor::Cyan, false, 0.0f, 0, 1.0f);
					}
					else if (Mode == 2 && State.SmoothedDensity[Index] > UE_SMALL_NUMBER)
					{
						const float Alpha = FMath::Clamp(State.SmoothedDensity[Index], 0.0f, 1.0f);
						DrawDebugPoint(&World, Position, 9.0f, FLinearColor(Alpha, 1.0f - Alpha, 0.05f).ToFColor(true));
					}
					else if (Mode == 3 && FMath::IsFinite(Field->TimeToGoal[Index]))
					{
						const float Alpha = FMath::Clamp(Field->TimeToGoal[Index] / 15.0f, 0.0f, 1.0f);
						DrawDebugPoint(&World, Position, 9.0f, FLinearColor(Alpha, 0.15f, 1.0f - Alpha).ToFColor(true));
					}
					else if (Mode == 4 && Field->Walkable[Index])
					{
						DrawDebugPoint(&World, Position, 8.0f, WalkableColor);
					}
				}
			}
		}

		if (Mode == 4)
		{
			for (const auto& Entry : Tiles)
			{
				const FBox2D Bounds = WindowBounds({ Entry.Key * ASMassCrowd::CacheTileSize, ASMassCrowd::CacheTileSize },
					Settings.CellSize);
				if (Entry.Value.Data.bStale && IsWithinDebugRange(Bounds.GetCenter()))
				{
					DrawDebugBox(&World, FVector(Bounds.GetCenter(), Z), FVector(Bounds.GetExtent(), 5.0), StaleColor);
				}
			}
		}
	}
#endif
};

bool UASMassCrowdFieldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASMassCrowdFieldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UASMonsterTargetSubsystem>();
	Runtime = MakeShared<FASCrowdFieldRuntime>();
}

void UASMassCrowdFieldSubsystem::Deinitialize()
{
	if (Runtime)
	{
		if (UNavigationSystemV1* System = Runtime->NavigationSystem.Get())
		{
			System->OnNavigationGenerationFinishedDelegate.RemoveDynamic(this, &UASMassCrowdFieldSubsystem::OnNavigationGenerated);
		}
		Runtime.Reset();
	}
	Super::Deinitialize();
}

void UASMassCrowdFieldSubsystem::OnNavigationGenerated(ANavigationData* NavData)
{
	if (Runtime && (!Runtime->NavMesh.IsValid() || NavData == Runtime->NavMesh.Get()))
	{
		if (Runtime->NavigationEventAtSeconds <= 0.0)
		{
			Runtime->NavigationEventAtSeconds = GetWorld()->GetTimeSeconds();
		}
		Runtime->bValidationRequested = true;
	}
}

void UASMassCrowdFieldSubsystem::Update(TConstArrayView<FASCrowdAgentSample> Agents, float DeltaTime,
	FASCrowdFrameStats& Stats, bool bUpdateObstacleSnapshot)
{
	UWorld* World = GetWorld();
	if (!Runtime || !World)
	{
		return;
	}
	const UASMonsterTargetSubsystem* Targets = World->GetSubsystem<UASMonsterTargetSubsystem>();
	if (!Targets)
	{
		return;
	}

	FASCrowdFieldRuntime& State = *Runtime;
	const bool bObserveFields = IsObservingFields();
	State.PublishCompleted(Stats, bObserveFields);

	UNavigationSystemV1* System = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (State.NavigationSystem.Get() != System)
	{
		if (UNavigationSystemV1* Previous = State.NavigationSystem.Get())
		{
			Previous->OnNavigationGenerationFinishedDelegate.RemoveDynamic(this, &UASMassCrowdFieldSubsystem::OnNavigationGenerated);
		}
		if (System)
		{
			System->OnNavigationGenerationFinishedDelegate.AddUniqueDynamic(this, &UASMassCrowdFieldSubsystem::OnNavigationGenerated);
		}
		State.NavigationSystem = System;
		State.bValidationRequested = true;
	}

	const auto& Settings = *GetDefault<UASMassCrowdSettings>();
	const double Now = World->GetTimeSeconds();
	if (bUpdateObstacleSnapshot)
	{
		State.UpdateObstacleSnapshot(*Targets);
	}

	if (const ARecastNavMesh* Mesh = ASMassCrowdNavMeshBaker::FindNavMesh(*World))
	{
		if (State.NavMesh.Get() != Mesh)
		{
			for (auto& Entry : State.Tiles)
			{
				Entry.Value.Data.bStale = true;
				Entry.Value.StaleAtSeconds = Now;
			}
			State.NavMesh = Mesh;
			State.bValidationRequested = true;
		}
		State.SelectFields(*World, *Mesh, *Targets, Settings, Agents, Now);
		if (State.PlaneZ.IsSet())
		{
			State.UpdateTiles(*Mesh, Settings, Now, Stats);
			State.UpdateDensityAndSchedule(Settings, Agents, DeltaTime, Now, Stats);
		}
	}
	Stats.PlaneZ = State.PlaneZ;
	Stats.ActiveObstacles = State.ActiveObstacles.Num();
	if (bObserveFields)
	{
		State.RecordObservedPlayerFields(*World, *Targets, Agents);
	}

#if ENABLE_DRAW_DEBUG
	const int32 DebugMode = ASMassCrowd::GetDebugMode();
	if (DebugMode > 0 && State.PlaneZ.IsSet())
	{
		State.DrawDebug(*World, Settings, DebugMode);
	}
#endif
}

TSharedPtr<const FASCrowdField> UASMassCrowdFieldSubsystem::FindField(FASTargetHandle Target) const
{
	const FTargetField* Field = Runtime ? Runtime->Fields.Find(Target) : nullptr;
	return Field ? Field->Published : nullptr;
}

TOptional<FASCrowdFieldWindow> UASMassCrowdFieldSubsystem::FindFieldWindow(FASTargetHandle Target) const
{
	const FTargetField* Field = Runtime ? Runtime->Fields.Find(Target) : nullptr;
	return Field && Field->Window.Size > 0 ? TOptional<FASCrowdFieldWindow>(Field->Window) : TOptional<FASCrowdFieldWindow>();
}

TConstArrayView<float> UASMassCrowdFieldSubsystem::FindDensity(FASTargetHandle Target,
	const FASCrowdFieldWindow& Window) const
{
	const FTargetField* Field = Runtime ? Runtime->Fields.Find(Target) : nullptr;
	if (!Field || Field->Window != Window)
	{
		return {};
	}
	return MakeArrayView(Field->SmoothedDensity);
}

FASTargetHandle UASMassCrowdFieldSubsystem::FindBlockingObstacle(const FVector2D& Probe, float AgentRadiusWithPadding,
	bool bUseBodyDistance) const
{
	FASTargetHandle Closest;
	if (!Runtime)
	{
		return Closest;
	}

	double ClosestDistanceSquared = TNumericLimits<double>::Max();
	for (const auto& Obstacle : Runtime->ActiveObstacles)
	{
		const double DistanceSquared = bUseBodyDistance ? ASMassCrowdObstacles::DistanceSquaredToShape(Obstacle.Value, Probe)
			: FVector2D::DistSquared(Obstacle.Value.Center, Probe);
		const bool bOverlaps = bUseBodyDistance ? DistanceSquared <= FMath::Square(static_cast<double>(AgentRadiusWithPadding))
			: ASMassCrowdObstacles::Contains(Obstacle.Value, Probe, AgentRadiusWithPadding);
		if (!bOverlaps)
		{
			continue;
		}
		if (DistanceSquared < ClosestDistanceSquared ||
			(DistanceSquared == ClosestDistanceSquared && TargetLess(Obstacle.Key, Closest)))
		{
			Closest = Obstacle.Key;
			ClosestDistanceSquared = DistanceSquared;
		}
	}
	return Closest;
}

const FASCrowdNavTile* UASMassCrowdFieldSubsystem::FindCachedTile(FIntPoint Tile) const
{
	const FTile* Cached = Runtime ? Runtime->Tiles.Find(Tile) : nullptr;
	return Cached ? &Cached->Data : nullptr;
}

TConstArrayView<FASCrowdObstacle> UASMassCrowdFieldSubsystem::GetSolverObstacles() const
{
	return Runtime ? TConstArrayView<FASCrowdObstacle>(Runtime->SolverObstacles) : TConstArrayView<FASCrowdObstacle>();
}

const FASCrowdField* UASMassCrowdFieldSubsystem::FindSolverFieldAt(FASTargetHandle PreferredTarget,
	FVector2D Position) const
{
	if (!Runtime)
	{
		return nullptr;
	}
	const float CellSize = GetDefault<UASMassCrowdSettings>()->CellSize;
	const FIntPoint Cell = ASMassCrowdGrid::WorldToCell(Position, CellSize);
	if (const FTargetField* Preferred = Runtime->Fields.Find(PreferredTarget);
		Preferred && Preferred->Published && CellIndex(Preferred->Published->Window, Cell) != INDEX_NONE)
	{
		return Preferred->Published.Get();
	}
	for (const auto& Entry : Runtime->Fields)
	{
		const FASCrowdField* Field = Entry.Value.Published.Get();
		if (Field && CellIndex(Field->Window, Cell) != INDEX_NONE)
		{
			return Field;
		}
	}
	return nullptr;
}

bool UASMassCrowdFieldSubsystem::IsSolverCellWalkable(FVector2D Position) const
{
	const float CellSize = GetDefault<UASMassCrowdSettings>()->CellSize;
	const FIntPoint Cell = ASMassCrowdGrid::WorldToCell(Position, CellSize);
	const FIntPoint Tile = CellToTile(Cell);
	const FASCrowdNavTile* Cached = FindCachedTile(Tile);
	if (!Cached)
	{
		return false;
	}
	const FIntPoint Local = Cell - Tile * ASMassCrowd::CacheTileSize;
	const int32 Index = Local.Y * ASMassCrowd::CacheTileSize + Local.X;
	return Cached->Walkable.IsValidIndex(Index) && Cached->Walkable[Index];
}

TOptional<float> UASMassCrowdFieldSubsystem::SampleSolverTimeToGoal(FASTargetHandle Target,
	FVector2D Position) const
{
	const FTargetField* State = Runtime ? Runtime->Fields.Find(Target) : nullptr;
	const FASCrowdField* Field = State ? State->Published.Get() : nullptr;
	if (!Field)
	{
		return {};
	}
	const float CellSize = GetDefault<UASMassCrowdSettings>()->CellSize;
	const int32 Index = CellIndex(Field->Window, ASMassCrowdGrid::WorldToCell(Position, CellSize));
	return Field->TimeToGoal.IsValidIndex(Index) && FMath::IsFinite(Field->TimeToGoal[Index])
		? TOptional<float>(Field->TimeToGoal[Index]) : TOptional<float>();
}

#if WITH_DEV_AUTOMATION_TESTS
void UASMassCrowdFieldSubsystem::SetFlowArrivalTestState(TSharedPtr<const FASCrowdField> Field,
	FASTargetHandle ObstacleHandle, const FASCrowdObstacle* Obstacle)
{
	check(Runtime);
	if (Field)
	{
		FTargetField& State = Runtime->Fields.FindOrAdd(Field->Target);
		State.Window = Field->Window;
		State.Published = MoveTemp(Field);
	}
	if (ObstacleHandle.IsValid())
	{
		if (Obstacle)
		{
			Runtime->ActiveObstacles.Add(ObstacleHandle, *Obstacle);
		}
		else
		{
			Runtime->ActiveObstacles.Remove(ObstacleHandle);
		}
	}
}
#endif
