#include "Mass/Monster/Testing/ASMassMonsterNavigationBenchmark.h"

#include "Algo/Accumulate.h"
#include "Containers/Deque.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Items/Use/ASBarricadeActor.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Serialization/JsonSerializer.h"

CSV_DEFINE_CATEGORY(ASMassNavigationBenchmark, true);

namespace
{
	constexpr double InitialDrainSeconds = 2.0;
	constexpr double ProgressWindowSeconds = 1.0;
	constexpr double StationaryRadiusCm = 10.0;
	constexpr double StationaryCornerRadiusCm = 400.0;
	constexpr double StationaryMinSeconds = 1.0;
	constexpr double MaxStationarySampleGap = 0.25;
	constexpr double BarricadeAttackContactAllowanceCm = 10.0;
	constexpr int32 MinimumQueueAgents = 2;
	constexpr double Unobserved = -1.0;

	struct FBarricadeAttackStart
	{
		FMassEntityHandle Entity;
		FASTargetHandle Target;
		double Seconds = 0.0;
		FVector Position = FVector::ZeroVector;
		FASCrowdObstacle Obstacle;
		double RadiusCm = Unobserved;
		double PaddingCm = Unobserved;
		double AttackRangeCm = Unobserved;
		double DistanceCm = Unobserved;
		double LimitCm = Unobserved;

		bool IsMeasured() const { return DistanceCm >= 0.0; }
		bool IsWithinRange() const { return IsMeasured() && DistanceCm <= LimitCm; }
	};

	struct FBarricadeTargetEvent
	{
		FMassEntityHandle Entity;
		FASTargetHandle Target;
		double Seconds;
		EASMassBarricadeTargetEvent Event;
	};

	enum class EReason : uint8 { Invalidated, TargetChanged, Retry, First, GoalMoved, Exhausted, Count };
	const TCHAR* const ReasonNames[] =
		{TEXT("Invalidated"), TEXT("TargetChanged"), TEXT("Retry"), TEXT("First"), TEXT("GoalMoved"), TEXT("Exhausted")};
	const TCHAR* const PurposeNames[] =
		{TEXT("Chase"), TEXT("EngagementSlot"), TEXT("EngagementWait"), TEXT("BlockingTarget"), TEXT("ReturnHome")};
	static_assert(UE_ARRAY_COUNT(ReasonNames) == static_cast<int32>(EReason::Count));
	static_assert(UE_ARRAY_COUNT(PurposeNames) == static_cast<int32>(EASMassNavigationPurpose::Count));

	struct FRequestCounts
	{
		int32 Eligible = 0;
		int32 Deferred = 0;
		int32 Attempted = 0;
		int32 FindPath = 0;
		int32 UnusableDeferred = 0;
		int32 Results[static_cast<int32>(EASMassNavigationResult::Count)] = {};
		double FindPathMs = 0.0;

		void Add(const FRequestCounts& Other)
		{
			Eligible += Other.Eligible;
			Deferred += Other.Deferred;
			Attempted += Other.Attempted;
			FindPath += Other.FindPath;
			UnusableDeferred += Other.UnusableDeferred;
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Results); ++Index)
			{
				Results[Index] += Other.Results[Index];
			}
			FindPathMs += Other.FindPathMs;
		}

		void Write(FJsonObject& Out) const
		{
			Out.SetNumberField(TEXT("eligible"), Eligible);
			Out.SetNumberField(TEXT("deferred"), Deferred);
			Out.SetNumberField(TEXT("attempted"), Attempted);
			Out.SetNumberField(TEXT("findPath"), FindPath);
			Out.SetNumberField(TEXT("unusableDeferred"), UnusableDeferred);
			Out.SetNumberField(TEXT("full"), Results[static_cast<int32>(EASMassNavigationResult::Full)]);
			Out.SetNumberField(TEXT("partial"), Results[static_cast<int32>(EASMassNavigationResult::Partial)]);
			Out.SetNumberField(TEXT("failed"), Results[static_cast<int32>(EASMassNavigationResult::Failed)]);
			Out.SetNumberField(TEXT("findPathMs"), FindPathMs);
		}
	};

	constexpr int32 ReasonCount = UE_ARRAY_COUNT(ReasonNames);
	constexpr int32 PurposeCount = UE_ARRAY_COUNT(PurposeNames);

	struct FPhase
	{
		FRequestCounts Total;
		FRequestCounts Breakdown[ReasonCount][PurposeCount];
		TArray<double> FirstWait;
		TArray<double> RefreshWait;
		int32 Canceled = 0;
		double CanceledMax = 0.0;
		int32 Pending = 0;
		double PendingMax = 0.0;
		int32 PendingOldestEntity = INDEX_NONE;
		int32 CanceledOldestEntity = INDEX_NONE;
	};

	struct FPendingRequest
	{
		FASTargetHandle Target;
		EASMassNavigationPurpose Purpose = EASMassNavigationPurpose::Chase;
		EReason Reason = EReason::First;
		int32 SlotIndex = INDEX_NONE;
		double Since = 0.0;
		uint64 LastSeenFrame = 0;
		bool bSteady = false;
		bool bRefresh = false;
	};

	struct FProgressSample
	{
		double Time;
		double Distance;
	};

	struct FRouteLeg
	{
		FVector Start;
		FVector Direction;
		double Length;
		double DistanceAtStart;
	};

	struct FArrivalSample
	{
		double Seconds;
		double Lateral;
	};

	struct FPeakArrivalWindow
	{
		int32 Count = 0;
		double StartSeconds = Unobserved;
		double LateralSpan = Unobserved;
	};

	struct FStationaryEpisode
	{
		FMassEntityHandle Entity;
		FVector Anchor = FVector::ZeroVector;
		FASMassNavigationMovementSample Last;
		double Start = Unobserved;
		double End = Unobserved;
		double UsableMoveSeconds = 0.0;
		double NoPathSeconds = 0.0;
		double NonMoveActionSeconds = 0.0;
		double SteeringBehindSeconds = 0.0;
		double NoMotionProposedSeconds = 0.0;
		double BodyLimitedSeconds = 0.0;
		double ControlledSeconds = 0.0;
		double ProposedCm = 0.0;
		double AppliedCm = 0.0;
		int32 PathAttemptsAtStart = 0;
		int32 PathAttempts = 0;
		int32 CornerIndex = INDEX_NONE;
		bool bObservedAtEnd = false;
		bool bRearApproach = false;
	};

	struct FCornerCrossing
	{
		FVector Location = FVector::ZeroVector;
		double Seconds = Unobserved;
		double Transverse = 0.0;
		uint64 Frame = MAX_uint64;
	};

	struct FCornerObservation
	{
		FASMassNavigationCornerSample Geometry;
		FMassEntityHandle Entity;
		FCornerCrossing Entrance;
		FCornerCrossing Turn;
		FCornerCrossing FirstBodyLimit;
		FCornerCrossing Exit;
	};

	struct FAgent
	{
		FVector Previous = FVector::ZeroVector;
		double Spawn = 0.0;
		double LastSample = 0.0;
		double Entrance = Unobserved;
		double Exit = Unobserved;
		double ExitLateral = 0.0;
		double StallSeconds = 0.0;
		double BodyContactSeconds = 0.0;
		double MaxAttemptWaitSeconds = 0.0;
		double MaxCanceledWaitSeconds = 0.0;
		TOptional<FVector> RejectedEntranceCrossing;
		TOptional<FVector> RejectedExitCrossing;
		TDeque<FProgressSample> ProgressHistory;
		FStationaryEpisode Stationary;
		FVector2D WallStationaryAnchor = FVector2D::ZeroVector;
		double WallStationaryStart = Unobserved;
		double WallStationaryLast = Unobserved;
		bool bWallStationaryObserved = false;
		TOptional<FPendingRequest> Pending;
		FASTargetHandle LastTarget;
		FASTargetHandle LastBarricadePrimaryTarget;
		EASMassNavigationPurpose LastPurpose = EASMassNavigationPurpose::Chase;
		int32 LastSlotIndex = INDEX_NONE;
		int32 InitialDeferredFrames = 0;
		int32 SteadyDeferredFrames = 0;
		int32 PathAttempts = 0;
		int32 FirstObservedCorner = INDEX_NONE;
		EReason AttemptReason = EReason::First;
		EASMassNavigationPurpose AttemptPurpose = EASMassNavigationPurpose::Chase;
		bool bAttempted = false;
		bool bLastFailed = false;
		bool bEverHadPath = false;
		bool bExitWithoutEntrance = false;
		bool bSlotBeforeExit = false;
		bool bRejectedEntranceOutsideWidth = false;
	};

	struct FBenchmarkFrame
	{
		double Start = 0.0;
		double End = 0.0;
		double WorldTickMs = 0.0;
		double WallTime = 0.0;
		double PendingMax = 0.0;
		double CanceledMax = 0.0;
		double ArrivalLateralMin = 0.0;
		double ArrivalLateralMax = 0.0;
		FRequestCounts Requests;
		int32 Spawned = 0;
		int32 Entered = 0;
		int32 Exited = 0;
		int32 OrderedArrivals = 0;
		int32 Queue = 0;
		int32 Stalled = 0;
		int32 BodyContact = 0;
		int32 PressureWait = 0;
		int32 FirstPathWait = 0;
		int32 NoPath = 0;
		int32 SlotOrAttack = 0;
		int32 HitReaction = 0;
		int32 DeadOrMissing = 0;
		int32 States[static_cast<int32>(EASMassMonsterState::Dead) + 1] = {};
		int32 Pending = 0;
		int32 Canceled = 0;
		bool bSteady = false;
	};

	struct FSecond
	{
		FRequestCounts Requests;
		double QueueSeconds = 0.0;
		double ObservedSeconds = 0.0;
		int32 Entered = 0;
		int32 Exited = 0;
		int32 QueueExited = 0;
		int32 PeakQueue = 0;
		int32 PeakPending = 0;
		int32 SteadyDeferred = 0;
	};

	TMap<const UWorld*, FASMassMonsterNavigationBenchmark*> ActiveRuns;

	double ForwardDistance(const FASMassNavigationGate& Gate, const FVector& Position)
	{
		return FVector::DotProduct(Position - Gate.Center, Gate.Forward);
	}

	double LateralDistance(const FASMassNavigationGate& Gate, const FVector& Position)
	{
		return FVector::DotProduct(Position - Gate.Center, FVector::CrossProduct(FVector::UpVector, Gate.Forward));
	}

	bool IsWithinGate(const FASMassNavigationGate& Gate, const FVector& Position)
	{
		return FMath::Abs(Position.Z - Gate.Center.Z) <= Gate.HalfHeight
			&& FMath::Abs(LateralDistance(Gate, Position)) <= Gate.HalfWidth;
	}

	TOptional<double> ForwardCrossing(const FASMassNavigationGate& Gate, const FVector& From, const FVector& To,
		TOptional<FVector>& FirstRejectedCrossing, bool* bRejectedOutsideWidth = nullptr)
	{
		const double Before = ForwardDistance(Gate, From);
		const double After = ForwardDistance(Gate, To);
		if (Before >= 0.0 || After < 0.0)
		{
			return {};
		}
		const double Fraction = -Before / (After - Before);
		const FVector Position = FMath::Lerp(From, To, Fraction);
		if (IsWithinGate(Gate, Position))
		{
			return Fraction;
		}
		if (!FirstRejectedCrossing)
		{
			FirstRejectedCrossing = Position;
		}
		if (bRejectedOutsideWidth && FMath::Abs(Position.Z - Gate.Center.Z) <= Gate.HalfHeight)
		{
			*bRejectedOutsideWidth = true;
		}
		return {};
	}

	double CornerTransverse(const FASMassNavigationGate& Gate, const FVector& Position, double TurnSign)
	{
		return -TurnSign * LateralDistance(Gate, Position);
	}

	void ObserveCornerCrossing(FCornerCrossing& Out, const FASMassNavigationGate& Gate, double TurnSign,
		const FAgent& Agent, const FVector& Location, double Now)
	{
		if (Out.Seconds >= 0.0)
		{
			return;
		}
		TOptional<FVector> Rejected;
		if (const TOptional<double> Fraction = ForwardCrossing(Gate, Agent.Previous, Location, Rejected))
		{
			Out.Seconds = FMath::Lerp(Agent.LastSample, Now, *Fraction);
			Out.Location = FMath::Lerp(Agent.Previous, Location, *Fraction);
			Out.Transverse = CornerTransverse(Gate, Out.Location, TurnSign);
			Out.Frame = GFrameCounter;
		}
	}

	void ObserveCorner(FCornerObservation& Corner, const FAgent& Agent, const FASMassNavigationMovementSample& Sample,
		double Now, bool bBodyLimited)
	{
		if (Corner.Exit.Seconds >= 0.0)
		{
			return;
		}
		const FASMassNavigationCornerSample& Geometry = Corner.Geometry;
		ObserveCornerCrossing(Corner.Entrance, Geometry.Entrance, Geometry.TurnSign, Agent, Sample.Location, Now);
		// Only attach turn and exit crossings to an observed entrance through this same section.
		if (Corner.Entrance.Seconds < 0.0)
		{
			return;
		}
		ObserveCornerCrossing(Corner.Turn, Geometry.Turn, Geometry.TurnSign, Agent, Sample.Location, Now);
		ObserveCornerCrossing(Corner.Exit, Geometry.Exit, Geometry.TurnSign, Agent, Sample.Location, Now);
		if (bBodyLimited && Corner.FirstBodyLimit.Seconds < 0.0
			&& (Corner.Entrance.Frame == GFrameCounter || ForwardDistance(Geometry.Entrance, Agent.Previous) >= 0.0)
			&& ForwardDistance(Geometry.Exit, Agent.Previous) < 0.0)
		{
			Corner.FirstBodyLimit.Location = Sample.Location;
			Corner.FirstBodyLimit.Seconds = Now;
			Corner.FirstBodyLimit.Transverse = CornerTransverse(Geometry.Turn, Sample.Location, Geometry.TurnSign);
			Corner.FirstBodyLimit.Frame = GFrameCounter;
		}
	}

	TOptional<FVector> FindTurn(const FASMassNavigationGate& Entrance, const FASMassNavigationGate& Exit)
	{
		const double Cross = FVector::CrossProduct(Entrance.Forward, Exit.Forward).Z;
		if (FMath::IsNearlyZero(Cross))
		{
			return {};
		}
		const double Along = FVector::CrossProduct(Exit.Center - Entrance.Center, Exit.Forward).Z / Cross;
		return Entrance.Center + Along * Entrance.Forward;
	}

	double RouteProgress(const FASMassNavigationGate& Entrance, const FASMassNavigationGate& Exit,
		const TOptional<FVector>& Turn, const FVector& Position)
	{
		const double Approach = ForwardDistance(Entrance, Position);
		if (!Turn)
		{
			return Approach;
		}
		const double TurnDistance = ForwardDistance(Entrance, *Turn);
		const double PastTurn = FVector::DotProduct(Position - *Turn, Exit.Forward);
		const bool bInOutgoingLeg = Approach >= 0.0 && PastTurn > Entrance.HalfWidth
			&& FMath::Abs(FVector::DotProduct(Position - *Turn, Entrance.Forward)) <= Exit.HalfWidth;
		return bInOutgoingLeg ? TurnDistance + PastTurn - Entrance.HalfWidth : FMath::Min(Approach, TurnDistance);
	}

	double RouteProgress(TConstArrayView<FRouteLeg> Legs, const FVector& Position)
	{
		double BestDistanceSquared = TNumericLimits<double>::Max();
		double Progress = 0.0;
		for (int32 Index = 0; Index < Legs.Num(); ++Index)
		{
			const FRouteLeg& Leg = Legs[Index];
			double Along = FVector::DotProduct(Position - Leg.Start, Leg.Direction);
			// Keep measuring the approach before the entrance and positions just beyond the exit.
			if (Index > 0)
			{
				Along = FMath::Max(0.0, Along);
			}
			if (Index < Legs.Num() - 1)
			{
				Along = FMath::Min(Leg.Length, Along);
			}
			const double DistanceSquared = FVector::DistSquared2D(Position, Leg.Start + Along * Leg.Direction);
			if (DistanceSquared < BestDistanceSquared)
			{
				BestDistanceSquared = DistanceSquared;
				Progress = Leg.DistanceAtStart + Along;
			}
		}
		return Progress;
	}

	FPeakArrivalWindow PeakArrivalWindow(TArray<FArrivalSample> Arrivals, double ObservationEndSeconds)
	{
		Arrivals.Sort([](const FArrivalSample& A, const FArrivalSample& B) { return A.Seconds < B.Seconds; });
		FPeakArrivalWindow Peak;
		const double LastWindowStart = FMath::Max(0.0, ObservationEndSeconds - 1.0);
		int32 End = 0;
		for (int32 Start = 0; Start < Arrivals.Num(); ++Start)
		{
			const double WindowStart = FMath::Min(Arrivals[Start].Seconds, LastWindowStart);
			while (End < Arrivals.Num() && Arrivals[End].Seconds < WindowStart + 1.0)
			{
				++End;
			}
			const int32 Count = End - Start;
			if (Count >= Peak.Count)
			{
				double Minimum = Arrivals[Start].Lateral;
				double Maximum = Minimum;
				for (int32 Index = Start + 1; Index < End; ++Index)
				{
					Minimum = FMath::Min(Minimum, Arrivals[Index].Lateral);
					Maximum = FMath::Max(Maximum, Arrivals[Index].Lateral);
				}
				const double Span = Maximum - Minimum;
				if (Count > Peak.Count || Span > Peak.LateralSpan)
				{
					Peak = {Count, WindowStart, Span};
				}
			}
			if (WindowStart >= LastWindowStart)
			{
				break;
			}
		}
		return Peak;
	}

	void WriteObserved(FJsonObject& Out, FStringView Key, double Value)
	{
		if (Value >= 0.0)
		{
			Out.SetNumberField(Key, Value);
		}
		else
		{
			Out.SetField(Key, MakeShared<FJsonValueNull>());
		}
	}

	TSharedRef<FJsonObject> Distribution(TArray<double> Values)
	{
		Values.Sort();
		const int32 Count = Values.Num();
		const auto Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("count"), Count);
		WriteObserved(*Out, TEXT("median"), Count ? (Values[(Count - 1) / 2] + Values[Count / 2]) * 0.5 : Unobserved);
		WriteObserved(*Out, TEXT("p95"), Count ? Values[FMath::CeilToInt(Count * 0.95) - 1] : Unobserved);
		return Out;
	}

	double CrowdP95(TArray<double> Values)
	{
		if (Values.IsEmpty())
		{
			return Unobserved;
		}
		Values.Sort();
		return Values[FMath::CeilToInt(Values.Num() * 0.95) - 1];
	}

	constexpr const TCHAR* CrowdOverlapPairNames[] = {
		TEXT("freeFree"), TEXT("freeFixed"), TEXT("fixedFixed"), TEXT("monsterPlayer")
	};
	static_assert(UE_ARRAY_COUNT(CrowdOverlapPairNames) == FASCrowdOverlapStats::PairCount);

	FString MakeCrowdCsvHeader()
	{
		FString Header = TEXT("frame,timeSeconds,activeFields,buildsCompleted,buildMs,flowAgents,nonFlowAgents,enters,exits,maxDensity,solverMs,solverPairs,maxOverlapFraction,navClamps,squeezeActive,activeObstacles,staleTiles,rebakes,obstaclePenetrations,excessOverlapAgentSeconds");
		for (const TCHAR* Pair : CrowdOverlapPairNames)
		{
			Header.Appendf(TEXT(",%sNearPlayerExcessOverlapAgentSeconds,%sFarFromPlayersExcessOverlapAgentSeconds"), Pair, Pair);
		}
		Header.AppendChar(TEXT('\n'));
		return Header;
	}

	struct FCrowdBenchmarkObservations
	{
		void Observe(const FASCrowdFrameStats& Stats, const float DeltaSeconds)
		{
			if (Stats.PlaneZ.IsSet())
			{
				Totals.PlaneZ = Stats.PlaneZ;
			}
			Totals.FieldBuildMs.Append(Stats.FieldBuildMs);
			Totals.FieldSwapLatencySeconds.Append(Stats.FieldSwapLatencySeconds);
			Totals.TileRebakeLatencySeconds.Append(Stats.TileRebakeLatencySeconds);
			FlowAgentSeconds += Stats.FlowAgents * static_cast<double>(DeltaSeconds);
			ChasingAgentSeconds += Stats.ChasingAgents * static_cast<double>(DeltaSeconds);
			Totals.Enters += Stats.Enters;
			Totals.Exits += Stats.Exits;
			Totals.SqueezeActivations += Stats.SqueezeActivations;
			Totals.OffPlanePolysSkipped += Stats.OffPlanePolysSkipped;
			Totals.TileValidations += Stats.TileValidations;
			Totals.Rebakes += Stats.Rebakes;
			Totals.BlockingFromFlow += Stats.BlockingFromFlow;
			Totals.StaleTileSeconds = FMath::Max(Totals.StaleTileSeconds, Stats.StaleTileSeconds);
		}

		void ObserveSolver(const FASCrowdFrameStats& Stats)
		{
			SolverMs.Add(Stats.SolverMs);
			Totals.NavClamps += Stats.NavClamps;
			Totals.ObstaclePenetrations += Stats.ObstaclePenetrations;
			Totals.ExemptInsideObstacleAgentFrames += Stats.ExemptInsideObstacleAgentFrames;
			Totals.StaticViolationAgentFrames += Stats.StaticViolationAgentFrames;
			Totals.UnresolvedObstacleOverlapAgentFrames += Stats.UnresolvedObstacleOverlapAgentFrames;
			Totals.ExcessOverlap.Add(Stats.ExcessOverlap);
			Totals.MaxOverlapFraction = FMath::Max(Totals.MaxOverlapFraction, Stats.MaxOverlapFraction);
		}

		void AppendFrame(const int32 Frame, const double Time, const FASCrowdFrameStats& Stats)
		{
			Csv.Appendf(TEXT("%d,%.6f,%d,%d,%.6f,%d,%d,%d,%d,%.6f,%.6f,%d,%.6f,%d,%d,%d,%d,%d,%d,%.6f"),
				Frame, Time, Stats.ActiveFields, Stats.FieldBuildMs.Num(), Algo::Accumulate(Stats.FieldBuildMs, 0.0),
				Stats.FlowAgents, Stats.NonFlowAgents, Stats.Enters, Stats.Exits, Stats.MaxDensity, Stats.SolverMs,
				Stats.SolverPairs, Stats.MaxOverlapFraction, Stats.NavClamps, Stats.SqueezeActive, Stats.ActiveObstacles,
				Stats.StaleTiles, Stats.Rebakes, Stats.ObstaclePenetrations, Stats.ExcessOverlap.AgentSeconds);
			for (int32 Pair = 0; Pair < FASCrowdOverlapStats::PairCount; ++Pair)
			{
				Csv.Appendf(TEXT(",%.6f,%.6f"), Stats.ExcessOverlap.NearByPair[Pair], Stats.ExcessOverlap.FarByPair[Pair]);
			}
			Csv.AppendChar(TEXT('\n'));
		}

		void WriteSummary(FJsonObject& Out) const
		{
			if (Totals.PlaneZ.IsSet())
			{
				Out.SetNumberField(TEXT("crowdPlaneZ"), Totals.PlaneZ.GetValue());
			}
			else
			{
				Out.SetField(TEXT("crowdPlaneZ"), MakeShared<FJsonValueNull>());
			}
			Out.SetNumberField(TEXT("crowdFieldBuilds"), Totals.FieldBuildMs.Num());
			WriteObserved(Out, TEXT("crowdFieldBuildMsP95"), CrowdP95(Totals.FieldBuildMs));
			WriteObserved(Out, TEXT("crowdFieldSwapLatencyP95"), CrowdP95(Totals.FieldSwapLatencySeconds));
			Out.SetNumberField(TEXT("crowdFlowAgentSecondsShare"), ChasingAgentSeconds > 0.0 ? FlowAgentSeconds / ChasingAgentSeconds : 0.0);
			Out.SetNumberField(TEXT("crowdEnterCount"), Totals.Enters);
			Out.SetNumberField(TEXT("crowdExitCount"), Totals.Exits);
			WriteObserved(Out, TEXT("crowdSolverMsP95"), CrowdP95(SolverMs));
			Out.SetNumberField(TEXT("crowdMaxOverlapFraction"), Totals.MaxOverlapFraction);
			const FASCrowdOverlapStats& Overlap = Totals.ExcessOverlap;
			Out.SetNumberField(TEXT("crowdExcessOverlapAgentSeconds"), Overlap.AgentSeconds);
			const auto OverlapBreakdown = MakeShared<FJsonObject>();
			OverlapBreakdown->SetNumberField(TEXT("nearPlayerAgentSeconds"), Overlap.NearPlayerAgentSeconds);
			OverlapBreakdown->SetNumberField(TEXT("farFromPlayersAgentSeconds"), Overlap.FarFromPlayersAgentSeconds);
			// A monster may appear in multiple pair kinds in one frame. The total and range
			// subtotals count each such monster once, regardless of the number of kinds.
			for (int32 Pair = 0; Pair < FASCrowdOverlapStats::PairCount; ++Pair)
			{
				const auto PairBreakdown = MakeShared<FJsonObject>();
				PairBreakdown->SetNumberField(TEXT("nearPlayerAgentSeconds"), Overlap.NearByPair[Pair]);
				PairBreakdown->SetNumberField(TEXT("farFromPlayersAgentSeconds"), Overlap.FarByPair[Pair]);
				OverlapBreakdown->SetObjectField(CrowdOverlapPairNames[Pair], PairBreakdown);
			}
			Out.SetObjectField(TEXT("crowdExcessOverlapBreakdown"), OverlapBreakdown);
			Out.SetNumberField(TEXT("crowdNavClampCount"), Totals.NavClamps);
			Out.SetNumberField(TEXT("crowdSqueezeActivations"), Totals.SqueezeActivations);
			Out.SetNumberField(TEXT("crowdOffPlanePolysSkipped"), Totals.OffPlanePolysSkipped);
			Out.SetNumberField(TEXT("crowdTileValidations"), Totals.TileValidations);
			Out.SetNumberField(TEXT("crowdTileRebakes"), Totals.Rebakes);
			WriteObserved(Out, TEXT("crowdTileRebakeLatencyP95"), CrowdP95(Totals.TileRebakeLatencySeconds));
			Out.SetNumberField(TEXT("crowdStaleTileSecondsMax"), Totals.StaleTileSeconds);
			Out.SetNumberField(TEXT("crowdObstaclePenetrationAgentFrames"), Totals.ObstaclePenetrations);
			Out.SetNumberField(TEXT("crowdExemptInsideObstacleAgentFrames"), Totals.ExemptInsideObstacleAgentFrames);
			Out.SetNumberField(TEXT("crowdStaticViolationAgentFrames"), Totals.StaticViolationAgentFrames);
			Out.SetNumberField(TEXT("crowdUnresolvedObstacleOverlapAgentFrames"), Totals.UnresolvedObstacleOverlapAgentFrames);
			Out.SetNumberField(TEXT("crowdBlockingFromFlow"), Totals.BlockingFromFlow);
		}

		FString Csv = MakeCrowdCsvHeader();
		FASCrowdFrameStats Totals;
		TArray<double> SolverMs;
		double FlowAgentSeconds = 0.0;
		double ChasingAgentSeconds = 0.0;
	};

	TSharedRef<FJsonObject> PhaseJson(const FPhase& Phase)
	{
		const auto Out = MakeShared<FJsonObject>();
		Phase.Total.Write(*Out);
		Out->SetObjectField(TEXT("firstWait"), Distribution(Phase.FirstWait));
		Out->SetObjectField(TEXT("refreshWait"), Distribution(Phase.RefreshWait));
		Out->SetNumberField(TEXT("canceledCount"), Phase.Canceled);
		Out->SetNumberField(TEXT("canceledMaxSeconds"), Phase.CanceledMax);
		Out->SetNumberField(TEXT("canceledOldestEntityIndex"), Phase.CanceledOldestEntity);
		Out->SetNumberField(TEXT("pendingCount"), Phase.Pending);
		Out->SetNumberField(TEXT("pendingMaxSeconds"), Phase.PendingMax);
		Out->SetNumberField(TEXT("pendingOldestEntityIndex"), Phase.PendingOldestEntity);
		const auto FindPathByPurpose = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Breakdown;
		for (int32 Purpose = 0; Purpose < PurposeCount; ++Purpose)
		{
			double FindPathMs = 0.0;
			for (int32 Reason = 0; Reason < ReasonCount; ++Reason)
			{
				const FRequestCounts& Counts = Phase.Breakdown[Reason][Purpose];
				FindPathMs += Counts.FindPathMs;
				const auto Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("reason"), ReasonNames[Reason]);
				Row->SetStringField(TEXT("purpose"), PurposeNames[Purpose]);
				Counts.Write(*Row);
				Breakdown.Add(MakeShared<FJsonValueObject>(Row));
			}
			FindPathByPurpose->SetNumberField(FStringView(PurposeNames[Purpose]), FindPathMs);
		}
		Out->SetObjectField(TEXT("findPathByPurpose"), FindPathByPurpose);
		Out->SetArrayField(TEXT("requestBreakdown"), Breakdown);
		return Out;
	}
}

struct FASMassMonsterNavigationBenchmark::FState
{
	FState(UWorld& InWorld, const FASMassNavigationRunInfo& InRun,
		const FASMassNavigationGate& InEntrance, const FASMassNavigationGate& InExit)
		: World(InWorld), Run(InRun), Entrance(InEntrance), Exit(InExit),
		Turn(Run.TurnCenter ? Run.TurnCenter : FindTurn(Entrance, Exit)), StartTime(World.GetTimeSeconds())
	{
		Agents.Reserve(Run.ExpectedCount);
		CornerObservations.Reserve(Run.ExpectedCount * Run.ObservedCorners.Num());
		Frames.Reserve(2048);
		Seconds.SetNum(1);
		const auto* Navigation = GetDefault<UASMassMonsterNavigationProcessor>();
		Budget = Navigation->GetPathRequestBudget();
		CorridorWidth = Navigation->GetCorridorWidth();
		OffsetFromBoundaries = Navigation->GetOffsetFromBoundaries();
		if (Turn && Run.SecondTurnCenter)
		{
			const FVector Points[] = {Entrance.Center, *Turn, *Run.SecondTurnCenter, Exit.Center};
			double Distance = 0.0;
			for (int32 Index = 1; Index < UE_ARRAY_COUNT(Points); ++Index)
			{
				const FVector Delta = Points[Index] - Points[Index - 1];
				const double Length = Delta.Size2D();
				if (Length > UE_SMALL_NUMBER)
				{
					RouteLegs.Add({Points[Index - 1], Delta.GetSafeNormal2D(), Length, Distance});
					Distance += Length;
				}
			}
		}
	}

	double Now() const { return World.GetTimeSeconds() - StartTime; }
	bool IsSteady() const { return AllSpawn >= 0.0 && Now() >= AllSpawn + InitialDrainSeconds; }
	FPhase& Phase(bool bSteady) { return bSteady ? Steady : Initial; }

	FASTargetHandle ResolveBarricadeFixtureTarget()
	{
		if (!BarricadeFixtureTarget.IsValid() && BarricadeAttackFixture.IsValid())
		{
			if (const auto* Targets = World.GetSubsystem<UASMonsterTargetSubsystem>())
			{
				BarricadeFixtureTarget = Targets->FindTargetForActor(BarricadeAttackFixture.Get());
				bResolvedBarricadeFixtureTarget |= BarricadeFixtureTarget.IsValid();
			}
		}
		return BarricadeFixtureTarget;
	}

	FSecond& GetSecond(double Elapsed)
	{
		const int32 Index = FMath::Max(0, FMath::FloorToInt(Elapsed));
		if (!Seconds.IsValidIndex(Index))
		{
			Seconds.SetNum(Index + 1);
		}
		return Seconds[Index];
	}

	void AccumulateObservedTime(double Start, double End, bool bHadQueue)
	{
		while (Start < End)
		{
			const double BucketEnd = FMath::Min(End, FMath::FloorToDouble(Start) + 1.0);
			FSecond& Bucket = GetSecond(Start);
			Bucket.ObservedSeconds += BucketEnd - Start;
			if (bHadQueue)
			{
				Bucket.QueueSeconds += BucketEnd - Start;
			}
			Start = BucketEnd;
		}
	}

	void Cancel(FMassEntityHandle Entity, FAgent& Agent)
	{
		FPhase& SourcePhase = Phase(Agent.Pending->bSteady);
		const double Age = Now() - Agent.Pending->Since;
		++SourcePhase.Canceled;
		if (Age >= SourcePhase.CanceledMax)
		{
			SourcePhase.CanceledMax = Age;
			SourcePhase.CanceledOldestEntity = Entity.Index;
		}
		++Frame.Canceled;
		Frame.CanceledMax = FMath::Max(Frame.CanceledMax, Age);
		Agent.MaxCanceledWaitSeconds = FMath::Max(Agent.MaxCanceledWaitSeconds, Age);
		Agent.Pending.Reset();
	}

	void OnTickStart(UWorld* InWorld, ELevelTick Tick, float DeltaSeconds)
	{
		if (InWorld == &World)
		{
			TickStartedAt = FPlatformTime::Seconds();
		}
	}

	void OnTickEnd(UWorld* InWorld, ELevelTick Tick, float DeltaSeconds)
	{
		if (InWorld != &World || (!Frames.IsEmpty() && Now() <= Frames.Last().End))
		{
			return;
		}
		TRACE_CPUPROFILER_EVENT_SCOPE(ASMassNavigationBenchmarkFrame);
		Frame.WallTime = FPlatformTime::Seconds();
		Frame.WorldTickMs = TickStartedAt > 0.0 ? (Frame.WallTime - TickStartedAt) * 1000.0 : Unobserved;
		Frame.Start = Frames.IsEmpty() ? 0.0 : Frames.Last().End;
		Frame.End = Now();
		Frame.bSteady = IsSteady();
		Frame.Spawned = Agents.Num();
		int32 Alive = 0;
		for (const int32 Count : Frame.States)
		{
			Alive += Count;
		}
		Frame.DeadOrMissing = Frame.Spawned - Alive;
		const FASTargetHandle FixtureTarget = ResolveBarricadeFixtureTarget();
		const auto* MassSubsystem = BarricadeAttackFixture.IsValid() && FixtureTarget.IsValid()
			? World.GetSubsystem<UMassEntitySubsystem>() : nullptr;
		const FMassEntityManager* Entities = MassSubsystem ? &MassSubsystem->GetEntityManager() : nullptr;
		for (auto& Pair : Agents)
		{
			if (Entities && Entities->IsEntityValid(Pair.Key))
			{
				const auto* Target = Entities->GetFragmentDataPtr<FASMassMonsterTargetFragment>(Pair.Key);
				const bool bSelectedFixture = Target && Target->PrimaryTarget == FixtureTarget;
				if (bSelectedFixture && Pair.Value.LastBarricadePrimaryTarget != FixtureTarget)
				{
					BarricadeTargetEvents.Add({Pair.Key, FixtureTarget, Frame.End, EASMassBarricadeTargetEvent::PrimarySelected});
				}
				Pair.Value.LastBarricadePrimaryTarget = bSelectedFixture ? FixtureTarget : FASTargetHandle();
			}
			if (!Pair.Value.Pending)
			{
				continue;
			}
			if (Pair.Value.Pending->LastSeenFrame != GFrameCounter)
			{
				Cancel(Pair.Key, Pair.Value);
				continue;
			}
			++Frame.Pending;
			Frame.PendingMax = FMath::Max(Frame.PendingMax, Frame.End - Pair.Value.Pending->Since);
		}

		const bool bHadQueue = !Frames.IsEmpty() && Frames.Last().Queue >= MinimumQueueAgents;
		AccumulateObservedTime(Frame.Start, Frame.End, bHadQueue);
		FSecond& Bucket = GetSecond(Frame.End);
		Bucket.Requests.Add(Frame.Requests);
		Bucket.PeakQueue = FMath::Max(Bucket.PeakQueue, Frame.Queue);
		Bucket.PeakPending = FMath::Max(Bucket.PeakPending, Frame.Pending);
		if (Frame.bSteady)
		{
			Bucket.SteadyDeferred += Frame.Requests.Deferred;
		}

		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Eligible, Frame.Requests.Eligible, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Deferred, Frame.Requests.Deferred, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Attempted, Frame.Requests.Attempted, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, FindPath, Frame.Requests.FindPath, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Pending, Frame.Pending, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Entered, Frame.Entered, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, Exited, Frame.Exited, ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(ASMassNavigationBenchmark, QueueAgents, Frame.Queue, ECsvCustomStatOp::Set);
		if (Frame.Entered > 0 && !bEntranceMarked)
		{
			bEntranceMarked = true;
			TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.FirstEntrance %.3f"), FirstEntrance);
			CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.FirstEntrance %.3f"), FirstEntrance);
		}
		if (Frame.Exited > 0 && !bExitMarked)
		{
			bExitMarked = true;
			TRACE_BOOKMARK(TEXT("MassNavigationBenchmark.FirstExit %.3f"), FirstExit);
			CSV_EVENT_GLOBAL(TEXT("MassNavigationBenchmark.FirstExit %.3f"), FirstExit);
		}
		if (!bHasCrowdFrame)
		{
			CrowdFrame.NonFlowAgents = Alive;
		}
		Crowd.AppendFrame(Frames.Num(), Frame.End, CrowdFrame);
		CrowdFrame = {};
		bHasCrowdFrame = false;
		Frames.Add(Frame);
		Frame = {};
	}

	void RemoveCallbacks()
	{
		FWorldDelegates::OnWorldTickStart.Remove(TickStartHandle);
		FWorldDelegates::OnWorldTickEnd.Remove(TickEndHandle);
	}

	bool IsRearApproach(const FVector& Location, double DistanceToFirstCornerSq) const
	{
		if (Run.StationaryCorners.IsEmpty() || Run.ObservedCorners.IsEmpty()
			|| DistanceToFirstCornerSq < FMath::Square(StationaryCornerRadiusCm))
		{
			return false;
		}
		const FASMassNavigationGate& FirstCornerEntrance = Run.ObservedCorners[0].Entrance;
		return FVector::DotProduct(Location - Run.StationaryCorners[0], FirstCornerEntrance.Forward) < 0.0
			&& IsWithinGate(FirstCornerEntrance, Location);
	}

	void CloseStationary(FAgent& Agent, bool bObservedAtEnd = false)
	{
		FStationaryEpisode& Episode = Agent.Stationary;
		if (Episode.Start >= 0.0 && Episode.End - Episode.Start >= StationaryMinSeconds)
		{
			Episode.bObservedAtEnd = bObservedAtEnd;
			StationaryEpisodes.Add(MoveTemp(Episode));
		}
		Episode.Start = Unobserved;
	}

	void ObserveStationary(FMassEntityHandle Entity, FAgent& Agent, const FASMassNavigationMovementSample& Sample,
		double Now)
	{
		int32 CornerIndex = INDEX_NONE;
		bool bRearApproach = false;
		double CornerDistanceSq = FMath::Square(StationaryCornerRadiusCm);
		if (Agent.Exit < 0.0)
		{
			for (int32 Index = 0; Index < Run.StationaryCorners.Num(); ++Index)
			{
				const double DistanceSq = FVector::DistSquared2D(Sample.Location, Run.StationaryCorners[Index]);
				if (DistanceSq <= CornerDistanceSq && FMath::Abs(Sample.Location.Z - Run.StationaryCorners[Index].Z) <= Entrance.HalfHeight)
				{
					CornerIndex = Index;
					CornerDistanceSq = DistanceSq;
				}
			}
			if (CornerIndex == INDEX_NONE && !Run.StationaryCorners.IsEmpty())
			{
				bRearApproach = IsRearApproach(Sample.Location, FVector::DistSquared2D(Sample.Location, Run.StationaryCorners[0]));
			}
		}
		FStationaryEpisode& Episode = Agent.Stationary;
		if (CornerIndex == INDEX_NONE && !bRearApproach)
		{
			if (Episode.Start >= 0.0)
			{
				CloseStationary(Agent);
			}
			return;
		}
		if (Episode.Start >= 0.0 && (Episode.CornerIndex != CornerIndex || Episode.bRearApproach != bRearApproach
			|| Now - Episode.End > MaxStationarySampleGap
			|| FVector::DistSquared2D(Episode.Anchor, Sample.Location) > FMath::Square(StationaryRadiusCm)))
		{
			CloseStationary(Agent);
		}
		if (Episode.Start < 0.0)
		{
			Episode = {};
			Episode.Entity = Entity;
			Episode.CornerIndex = CornerIndex;
			Episode.bRearApproach = bRearApproach;
			Episode.Anchor = Sample.Location;
			Episode.Start = Now;
			Episode.End = Now;
			Episode.PathAttemptsAtStart = Agent.PathAttempts;
		}
		const double SampleDuration = FMath::Max(0.0, Now - Episode.End);
		Episode.End = Now;
		Episode.Last = Sample;
		Episode.PathAttempts = Agent.PathAttempts - Episode.PathAttemptsAtStart;
		const bool bControlled = Sample.bHit || Sample.bHasSlot || Sample.bHoldingOrAttacking || Sample.bPressureWait
			|| Sample.Behavior != EASMassMonsterState::Chase || Sample.bHasBlockingTarget;
		Episode.ControlledSeconds += bControlled ? SampleDuration : 0.0;
		Episode.UsableMoveSeconds += Sample.bUsablePath && Sample.bWantsMove ? SampleDuration : 0.0;
		Episode.NoPathSeconds += !Sample.bUsablePath ? SampleDuration : 0.0;
		Episode.NonMoveActionSeconds += !Sample.bWantsMove ? SampleDuration : 0.0;
		Episode.SteeringBehindSeconds += Sample.bSteeringFallingBehind ? SampleDuration : 0.0;
		if (Sample.bHasMovementStart && SampleDuration > 0.0)
		{
			const double Proposed = FVector::Dist2D(Sample.Start, Sample.Proposed);
			const double Applied = FVector::Dist2D(Sample.Start, Sample.Location);
			Episode.ProposedCm += Proposed;
			Episode.AppliedCm += Applied;
			Episode.NoMotionProposedSeconds += Proposed <= 0.01 ? SampleDuration : 0.0;
			if (Sample.bBodyContact && FVector::DistSquared2D(Sample.Proposed, Sample.Location) > FMath::Square(0.01))
			{
				Episode.BodyLimitedSeconds += SampleDuration;
			}
		}
	}

	void ObserveCornerTraversal(FAgent& Agent, const FASMassNavigationMovementSample& Sample, double Now)
	{
		const bool bBodyLimited = Sample.bHasMovementStart && Sample.bBodyContact
			&& FVector::DistSquared2D(Sample.Proposed, Sample.Location) > FMath::Square(0.01);
		if (Agent.FirstObservedCorner != INDEX_NONE)
		{
			for (int32 Index = 0; Index < Run.ObservedCorners.Num(); ++Index)
			{
				ObserveCorner(CornerObservations[Agent.FirstObservedCorner + Index], Agent, Sample, Now, bBodyLimited);
			}
		}
	}

	FString WriteCornerTraversal(FJsonObject& Out) const;
	FString WriteBarricadeAttacks(FJsonObject& Out) const;
	FString WriteBarricadeTargets(FJsonObject& Out) const;
	bool Write();

	UWorld& World;
	FASMassNavigationRunInfo Run;
	FASMassNavigationGate Entrance;
	FASMassNavigationGate Exit;
	TOptional<FVector> Turn;
	TArray<FRouteLeg, TInlineAllocator<3>> RouteLegs;
	TMap<FMassEntityHandle, FAgent> Agents;
	TArray<FStationaryEpisode> StationaryEpisodes;
	TArray<FCornerObservation> CornerObservations;
	TWeakObjectPtr<AASBarricadeActor> BarricadeAttackFixture;
	FASTargetHandle BarricadeFixtureTarget;
	TArray<FBarricadeAttackStart> BarricadeAttackStarts;
	TArray<FBarricadeTargetEvent> BarricadeTargetEvents;
	bool bTracksBarricadeAttacks = false;
	bool bResolvedBarricadeFixtureTarget = false;
	FCrowdBenchmarkObservations Crowd;
	FASCrowdFrameStats CrowdFrame;
	bool bHasCrowdFrame = false;
	TArray<FBenchmarkFrame> Frames;
	TArray<FSecond> Seconds;
	FBenchmarkFrame Frame;
	FPhase Initial;
	FPhase Steady;
	FDelegateHandle TickStartHandle;
	FDelegateHandle TickEndHandle;
	TOptional<FVector> PlayerStart;
	double StartTime;
	double TickStartedAt = 0.0;
	double FirstSpawn = Unobserved;
	double AllSpawn = Unobserved;
	double FirstEntrance = Unobserved;
	double FirstExit = Unobserved;
	double PlayerMaxDisplacement = 0.0;
	double ObservationEnd = 0.0;
	float CorridorWidth = 0.0f;
	float OffsetFromBoundaries = 0.0f;
	float ChaseBoundaryInsetScale = 0.0f;
	int32 Budget = 0;
	bool bEntranceMarked = false;
	bool bExitMarked = false;
};

FASMassMonsterNavigationBenchmark::FASMassMonsterNavigationBenchmark(UWorld& World, const FASMassNavigationRunInfo& Run,
	const FASMassNavigationGate& Entrance, const FASMassNavigationGate& Exit)
	: State(MakeUnique<FState>(World, Run, Entrance, Exit))
{
	check(IsInGameThread());
	check(!ActiveRuns.Contains(&World));
	ActiveRuns.Add(&World, this);
	State->TickStartHandle = FWorldDelegates::OnWorldTickStart.AddRaw(State.Get(), &FState::OnTickStart);
	State->TickEndHandle = FWorldDelegates::OnWorldTickEnd.AddRaw(State.Get(), &FState::OnTickEnd);
}

FASMassMonsterNavigationBenchmark::~FASMassMonsterNavigationBenchmark()
{
	if (State)
	{
		ActiveRuns.Remove(&State->World);
		State->RemoveCallbacks();
	}
}

FASMassMonsterNavigationBenchmark* FASMassMonsterNavigationBenchmark::Find(const UWorld* World)
{
	const auto* Run = ActiveRuns.Find(World);
	return Run ? *Run : nullptr;
}

void FASMassMonsterNavigationBenchmark::SetBarricadeAttackFixture(AASBarricadeActor* Barricade)
{
	check(IsInGameThread());
	State->BarricadeAttackFixture = Barricade;
	State->BarricadeFixtureTarget = FASTargetHandle();
	State->bTracksBarricadeAttacks |= IsValid(Barricade);
}

void FASMassMonsterNavigationBenchmark::RecordBarricadeTargetEvent(const FMassEntityHandle Entity,
	const FASTargetHandle Target, const EASMassBarricadeTargetEvent Event)
{
	if (!State->bTracksBarricadeAttacks || !Target.IsValid() || Target != State->ResolveBarricadeFixtureTarget()
		|| !State->Agents.Contains(Entity))
	{
		return;
	}
	check(IsInGameThread());
	State->BarricadeTargetEvents.Add({Entity, Target, State->Now(), Event});
}

void FASMassMonsterNavigationBenchmark::RecordBarricadeAttackStart(const FMassEntityManager& EntityManager,
	const FMassEntityHandle Entity, const FASTargetSnapshot& Target, const double StartTimeSeconds)
{
	const AASBarricadeActor* Barricade = State->BarricadeAttackFixture.Get();
	if (!Barricade || Barricade != Target.Actor.Get() || !State->Agents.Contains(Entity))
	{
		return;
	}
	check(IsInGameThread());

	FBarricadeAttackStart& Start = State->BarricadeAttackStarts.AddDefaulted_GetRef();
	Start.Entity = Entity;
	Start.Target = Target.Handle;
	Start.Seconds = StartTimeSeconds - State->StartTime;
	const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
	const FAgentRadiusFragment* Radius = EntityManager.GetFragmentDataPtr<FAgentRadiusFragment>(Entity);
	const FASMassMonsterConfigFragment* Config = EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
	if (!Transform || !Radius || !Config
		|| !UASMassMonsterActorSeparationProcessor::TryMakeObstacle(Target, Start.Obstacle) || !Start.Obstacle.bIsBox)
	{
		return;
	}

	Start.Position = Transform->GetTransform().GetLocation();
	Start.RadiusCm = Radius->Radius;
	Start.PaddingCm = GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding();
	Start.AttackRangeCm = Config->AttackRange;
	const double Limit = Start.RadiusCm + Start.PaddingCm + Start.AttackRangeCm + BarricadeAttackContactAllowanceCm;
	if (Start.Position.ContainsNaN() || !FMath::IsFinite(Limit) || Start.RadiusCm < 0.0 || Start.AttackRangeCm < 0.0)
	{
		return;
	}

	// Use the separation solver's live horizontal OBB and the actual center at attack start.
	const double Distance = FMath::Sqrt(ASMassCrowdObstacles::DistanceSquaredToShape(Start.Obstacle, FVector2D(Start.Position)));
	if (FMath::IsFinite(Distance))
	{
		Start.DistanceCm = Distance;
		Start.LimitCm = Limit;
	}
}

void FASMassMonsterNavigationBenchmark::RecordCrowdFrame(const FASCrowdFrameStats& Stats, const float DeltaSeconds)
{
	State->Crowd.Observe(Stats, DeltaSeconds);
	State->CrowdFrame = Stats;
	State->bHasCrowdFrame = true;
}

void FASMassMonsterNavigationBenchmark::RecordCrowdFlowFrame(const FASCrowdFrameStats& Stats, const float DeltaSeconds)
{
	if (!State->bHasCrowdFrame)
	{
		return;
	}

	FASCrowdFrameStats& Frame = State->CrowdFrame;
	Frame.FlowAgents = Stats.FlowAgents;
	Frame.NonFlowAgents = FMath::Max(0, Frame.NonFlowAgents - Stats.FlowAgents);
	Frame.Enters = Stats.Enters;
	Frame.Exits = Stats.Exits;
	Frame.SqueezeActive = Stats.SqueezeActive;
	Frame.SqueezeActivations = Stats.SqueezeActivations;
	Frame.BlockingFromFlow = Stats.BlockingFromFlow;
	State->Crowd.FlowAgentSeconds += Stats.FlowAgents * static_cast<double>(DeltaSeconds);
	State->Crowd.Totals.Enters += Stats.Enters;
	State->Crowd.Totals.Exits += Stats.Exits;
	State->Crowd.Totals.SqueezeActivations += Stats.SqueezeActivations;
	State->Crowd.Totals.BlockingFromFlow += Stats.BlockingFromFlow;
}

void FASMassMonsterNavigationBenchmark::RecordCrowdSolverFrame(const FASCrowdFrameStats& Stats)
{
	State->Crowd.ObserveSolver(Stats);
	FASCrowdFrameStats& Frame = State->CrowdFrame;
	Frame.SolverMs = Stats.SolverMs;
	Frame.SolverPairs = Stats.SolverPairs;
	Frame.MaxOverlapFraction = Stats.MaxOverlapFraction;
	Frame.ExcessOverlap = Stats.ExcessOverlap;
	Frame.NavClamps = Stats.NavClamps;
	Frame.ObstaclePenetrations = Stats.ObstaclePenetrations;
}

void FASMassMonsterNavigationBenchmark::RegisterSpawn(FMassEntityHandle Entity, const FVector& ActualLocation)
{
	const double Elapsed = State->Now();
	if (State->FirstSpawn < 0.0)
	{
		State->FirstSpawn = Elapsed;
	}
	FAgent& Agent = State->Agents.Add(Entity);
	Agent.Spawn = Elapsed;
	Agent.LastSample = Elapsed;
	Agent.Previous = ActualLocation;
	if (!State->Run.ObservedCorners.IsEmpty())
	{
		Agent.FirstObservedCorner = State->CornerObservations.Num();
		for (const FASMassNavigationCornerSample& Geometry : State->Run.ObservedCorners)
		{
			FCornerObservation& Corner = State->CornerObservations.AddDefaulted_GetRef();
			Corner.Geometry = Geometry;
			Corner.Entity = Entity;
		}
	}
}

void FASMassMonsterNavigationBenchmark::MarkSpawnComplete()
{
	State->AllSpawn = State->Now();
}

void FASMassMonsterNavigationBenchmark::RecordPlayerLocation(const FVector& Location)
{
	if (!State->PlayerStart)
	{
		State->PlayerStart = Location;
	}
	State->PlayerMaxDisplacement = FMath::Max(State->PlayerMaxDisplacement,
		FVector::Dist2D(Location, *State->PlayerStart));
}

void FASMassMonsterNavigationBenchmark::RecordNavigationSettings(int32 Budget, float CorridorWidth, float OffsetFromBoundaries,
	float ChaseBoundaryInsetScale)
{
	State->Budget = Budget;
	State->CorridorWidth = CorridorWidth;
	State->OffsetFromBoundaries = OffsetFromBoundaries;
	State->ChaseBoundaryInsetScale = ChaseBoundaryInsetScale;
}

void FASMassMonsterNavigationBenchmark::RecordPathCandidate(FMassEntityHandle Entity, FASTargetHandle Target,
	EASMassNavigationPurpose Purpose, bool bInvalidated, bool bGoalMoved, bool bUsablePath, bool bDeferred, int32 SlotIndex)
{
	FAgent* Agent = State->Agents.Find(Entity);
	if (!Agent)
	{
		return;
	}
	const bool bSteady = State->IsSteady();
	const bool bSamePending = Agent->Pending && Agent->Pending->Target == Target
		&& Agent->Pending->Purpose == Purpose && Agent->Pending->SlotIndex == SlotIndex;
	if (!bSamePending)
	{
		if (Agent->Pending)
		{
			State->Cancel(Entity, *Agent);
		}
		EReason Reason = EReason::Exhausted;
		if (bInvalidated)
		{
			Reason = EReason::Invalidated;
		}
		else if (Agent->bAttempted && Agent->LastTarget != Target)
		{
			Reason = EReason::TargetChanged;
		}
		else if (Agent->bLastFailed && Agent->LastPurpose == Purpose && Agent->LastSlotIndex == SlotIndex)
		{
			Reason = EReason::Retry;
		}
		else if (!Agent->bAttempted)
		{
			Reason = EReason::First;
		}
		else if (bGoalMoved)
		{
			Reason = EReason::GoalMoved;
		}
		Agent->Pending.Emplace(FPendingRequest{Target, Purpose, Reason, SlotIndex, State->Now(), GFrameCounter,
			bSteady, Agent->bEverHadPath});
	}
	FPendingRequest& Pending = *Agent->Pending;
	Pending.LastSeenFrame = GFrameCounter;
	if (bInvalidated)
	{
		Pending.Reason = EReason::Invalidated;
	}

	FRequestCounts Candidate;
	Candidate.Eligible = 1;
	Candidate.Deferred = bDeferred ? 1 : 0;
	Candidate.Attempted = bDeferred ? 0 : 1;
	Candidate.UnusableDeferred = bDeferred && !bUsablePath ? 1 : 0;
	FPhase& CurrentPhase = State->Phase(bSteady);
	State->Frame.Requests.Add(Candidate);
	CurrentPhase.Total.Add(Candidate);
	CurrentPhase.Breakdown[static_cast<int32>(Pending.Reason)][static_cast<int32>(Purpose)].Add(Candidate);
	if (bDeferred)
	{
		++(bSteady ? Agent->SteadyDeferredFrames : Agent->InitialDeferredFrames);
		return;
	}

	FPhase& SourcePhase = State->Phase(Pending.bSteady);
	const double Wait = State->Now() - Pending.Since;
	(Pending.bRefresh ? SourcePhase.RefreshWait : SourcePhase.FirstWait).Add(Wait);
	Agent->MaxAttemptWaitSeconds = FMath::Max(Agent->MaxAttemptWaitSeconds, Wait);
	Agent->AttemptReason = Pending.Reason;
	Agent->AttemptPurpose = Purpose;
	Agent->LastTarget = Target;
	Agent->LastPurpose = Purpose;
	Agent->LastSlotIndex = SlotIndex;
	Agent->bAttempted = true;
	Agent->Pending.Reset();
}

void FASMassMonsterNavigationBenchmark::RecordPathResult(FMassEntityHandle Entity, bool bFindPathCalled,
	EASMassNavigationResult Result, double FindPathMilliseconds)
{
	FAgent* Agent = State->Agents.Find(Entity);
	if (!Agent)
	{
		return;
	}
	FRequestCounts Outcome;
	Outcome.FindPath = bFindPathCalled ? 1 : 0;
	Outcome.FindPathMs = FindPathMilliseconds;
	Outcome.Results[static_cast<int32>(Result)] = 1;
	State->Frame.Requests.Add(Outcome);
	FPhase& Phase = State->Phase(State->IsSteady());
	Phase.Total.Add(Outcome);
	Phase.Breakdown[static_cast<int32>(Agent->AttemptReason)][static_cast<int32>(Agent->AttemptPurpose)].Add(Outcome);
	Agent->bLastFailed = Result == EASMassNavigationResult::Failed;
	Agent->bEverHadPath |= !Agent->bLastFailed;
	++Agent->PathAttempts;
}

void FASMassMonsterNavigationBenchmark::RecordMovement(FMassEntityHandle Entity, const FASMassNavigationMovementSample& Sample)
{
	FAgent* Agent = State->Agents.Find(Entity);
	if (!Agent)
	{
		return;
	}
	const double Now = State->Now();
	if (!Agent->bWallStationaryObserved)
	{
		if (Sample.bStaticContact && Sample.bWantsMove && !Sample.bHit && !Sample.bHoldingOrAttacking)
		{
			const FVector2D Position(Sample.Location);
			if (Agent->WallStationaryStart < 0.0 || Now - Agent->WallStationaryLast > MaxStationarySampleGap
				|| FVector2D::DistSquared(Agent->WallStationaryAnchor, Position) > FMath::Square(StationaryRadiusCm))
			{
				Agent->WallStationaryStart = Now;
				Agent->WallStationaryAnchor = Position;
			}
			Agent->WallStationaryLast = Now;
			Agent->bWallStationaryObserved = Now - Agent->WallStationaryStart >= StationaryMinSeconds;
		}
		else
		{
			Agent->WallStationaryStart = Unobserved;
		}
	}
	const FVector& Location = Sample.Location;
	const EASMassMonsterState Behavior = Sample.Behavior;
	FBenchmarkFrame& Frame = State->Frame;
	++Frame.States[static_cast<int32>(Behavior)];
	if (Agent->Exit < 0.0)
	{
		Agent->bSlotBeforeExit |= Sample.bHasSlot || Sample.bHoldingOrAttacking;
	}
	if (Agent->Exit < 0.0 || Agent->Entrance < 0.0)
	{
		const TOptional<double> Crossing = ForwardCrossing(State->Entrance, Agent->Previous, Location,
			Agent->RejectedEntranceCrossing, &Agent->bRejectedEntranceOutsideWidth);
		if (Crossing && Agent->Entrance < 0.0)
		{
			Agent->Entrance = FMath::Lerp(Agent->LastSample, Now, *Crossing);
			++Frame.Entered;
			++State->GetSecond(Agent->Entrance).Entered;
			State->FirstEntrance = State->FirstEntrance < 0.0 ? Agent->Entrance : FMath::Min(State->FirstEntrance, Agent->Entrance);
		}
	}
	if (Agent->Exit < 0.0)
	{
		if (const TOptional<double> Crossing = ForwardCrossing(
				State->Exit, Agent->Previous, Location, Agent->RejectedExitCrossing))
		{
			const double Time = FMath::Lerp(Agent->LastSample, Now, *Crossing);
			Agent->Exit = Time;
			Agent->ExitLateral = LateralDistance(State->Exit, FMath::Lerp(Agent->Previous, Location, *Crossing));
			Agent->bExitWithoutEntrance = Agent->Entrance < 0.0 || Time < Agent->Entrance;
			if (!Agent->bExitWithoutEntrance)
			{
				if (Frame.OrderedArrivals++ == 0)
				{
					Frame.ArrivalLateralMin = Agent->ExitLateral;
					Frame.ArrivalLateralMax = Agent->ExitLateral;
				}
				else
				{
					Frame.ArrivalLateralMin = FMath::Min(Frame.ArrivalLateralMin, Agent->ExitLateral);
					Frame.ArrivalLateralMax = FMath::Max(Frame.ArrivalLateralMax, Agent->ExitLateral);
				}
			}
			++Frame.Exited;
			FSecond& Bucket = State->GetSecond(Time);
			++Bucket.Exited;
			if (!State->Frames.IsEmpty() && State->Frames.Last().Queue >= MinimumQueueAgents)
			{
				++Bucket.QueueExited;
			}
			State->FirstExit = State->FirstExit < 0.0 ? Time : FMath::Min(State->FirstExit, Time);
		}
	}

	if (Agent->FirstObservedCorner != INDEX_NONE)
	{
		State->ObserveCornerTraversal(*Agent, Sample, Now);
	}
	const double SampleSeconds = Now - Agent->LastSample;
	Agent->Previous = Location;
	Agent->LastSample = Now;
	if (!State->Run.StationaryCorners.IsEmpty())
	{
		State->ObserveStationary(Entity, *Agent, Sample, Now);
	}
	if (Agent->Exit >= 0.0)
	{
		return;
	}
	Frame.BodyContact += Sample.bBodyContact ? 1 : 0;
	Agent->BodyContactSeconds += Sample.bBodyContact ? SampleSeconds : 0.0;
	Frame.HitReaction += Sample.bHit ? 1 : 0;
	Frame.SlotOrAttack += Sample.bHasSlot || Sample.bHoldingOrAttacking ? 1 : 0;
	Frame.PressureWait += Sample.bPressureWait ? 1 : 0;
	const auto CountEntranceQueue = [&]()
	{
		const double MouthDistance = ForwardDistance(State->Entrance, Location) - State->Entrance.QueuePlaneOffset;
		if (Agent->Entrance < 0.0 && MouthDistance < 0.0
			&& MouthDistance >= -State->Entrance.QueueDepth && IsWithinGate(State->Entrance, Location))
		{
			++Frame.Queue;
		}
	};
	if (!Sample.bHit && !Sample.bHasSlot && !Sample.bHoldingOrAttacking && !Sample.bPressureWait
		&& Behavior == EASMassMonsterState::Chase)
	{
		Frame.FirstPathWait += Agent->Pending && !Agent->bEverHadPath ? 1 : 0;
		Frame.NoPath += !Sample.bUsablePath && !(Agent->Pending && !Agent->bEverHadPath) ? 1 : 0;
	}

	auto& History = Agent->ProgressHistory;
	if (Sample.bHit || Sample.bHasSlot || Sample.bHoldingOrAttacking || Sample.bPressureWait
		|| !Sample.bUsablePath || !Sample.bWantsMove
		|| Behavior != EASMassMonsterState::Chase)
	{
		History.Reset();
		return;
	}
	if (SampleSeconds <= 0.0)
	{
		return;
	}
	const double Progress = State->RouteLegs.IsEmpty()
		? RouteProgress(State->Entrance, State->Exit, State->Turn, Location)
		: RouteProgress(State->RouteLegs, Location);
	History.EmplaceLast(FProgressSample{Now, Progress});
	const double WindowStart = Now - ProgressWindowSeconds;
	while (History.Num() > 1 && History[1].Time <= WindowStart)
	{
		History.PopFirst();
	}
	if (History.Num() < 2 || History.First().Time > WindowStart)
	{
		return;
	}
	const FProgressSample& Old = History.First();
	const FProgressSample& Next = History[1];
	const double ProgressAtStart = FMath::Lerp(Old.Distance, Next.Distance,
		(WindowStart - Old.Time) / (Next.Time - Old.Time));
	if (Progress - ProgressAtStart < Sample.Radius)
	{
		++Frame.Stalled;
		Agent->StallSeconds += SampleSeconds;
		CountEntranceQueue();
	}
}

bool FASMassMonsterNavigationBenchmark::Finish(double ObservationEndSeconds)
{
	// The scenario closes before the first Mass tick at or after the observation boundary.
	// Physics and path requests retain their last sampled state until that boundary.
	ActiveRuns.Remove(&State->World);
	State->RemoveCallbacks();
	if (State->Frames.IsEmpty())
	{
		State.Reset();
		return false;
	}
	const FBenchmarkFrame& Last = State->Frames.Last();
	State->ObservationEnd = ObservationEndSeconds;
	State->AccumulateObservedTime(Last.End, ObservationEndSeconds, Last.Queue >= MinimumQueueAgents);
	for (auto& Pair : State->Agents)
	{
		State->CloseStationary(Pair.Value, Pair.Value.Stationary.End == Last.End);
		if (const auto& Pending = Pair.Value.Pending)
		{
			FPhase& Phase = State->Phase(Pending->bSteady);
			++Phase.Pending;
			const double Age = FMath::Max(0.0, ObservationEndSeconds - Pending->Since);
			if (Age >= Phase.PendingMax)
			{
				Phase.PendingMax = Age;
				Phase.PendingOldestEntity = Pair.Key.Index;
			}
		}
	}
	const bool bWritten = State->Write();
	State.Reset();
	return bWritten;
}

FString FASMassMonsterNavigationBenchmark::FState::WriteCornerTraversal(FJsonObject& Out) const
{
	if (CornerObservations.IsEmpty())
	{
		return {};
	}

	const auto SectionJson = [](const FASMassNavigationGate& Gate)
	{
		const auto Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("center"), Gate.Center.ToString());
		Json->SetStringField(TEXT("forward"), Gate.Forward.ToString());
		Json->SetNumberField(TEXT("halfWidthCm"), Gate.HalfWidth);
		Json->SetNumberField(TEXT("halfHeightCm"), Gate.HalfHeight);
		return Json;
	};
	TArray<TSharedPtr<FJsonValue>> Sections;
	for (const FASMassNavigationCornerSample& Observation : Run.ObservedCorners)
	{
		const auto Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("cornerId"), FString::Printf(TEXT("%016llx"), Observation.CornerId));
		Json->SetNumberField(TEXT("turnSign"), Observation.TurnSign);
		Json->SetObjectField(TEXT("entrance"), SectionJson(Observation.Entrance));
		Json->SetObjectField(TEXT("turn"), SectionJson(Observation.Turn));
		Json->SetObjectField(TEXT("exit"), SectionJson(Observation.Exit));
		Sections.Add(MakeShared<FJsonValueObject>(Json));
	}
	Out.SetArrayField(TEXT("observedCornerSections"), Sections);
	Out.SetNumberField(TEXT("cornerTraversalRows"), CornerObservations.Num());
	FString Csv = TEXT("entityIndex,entitySerial,scope,cornerId,turnSign,")
		TEXT("entranceCenter,entranceForward,turnCenter,turnForward,exitCenter,exitForward,")
		TEXT("entranceSeconds,entranceTransverseCm,entranceLocation,turnSeconds,turnTransverseCm,turnLocation,")
		TEXT("firstBodyLimitSeconds,firstBodyLimitTurnTransverseCm,firstBodyLimitLocation,")
		TEXT("exitSeconds,exitTransverseCm,exitLocation,orderedTraversal,turnedBeforeFirstBodyLimit\n");
	const auto AppendCrossing = [&Csv](const FCornerCrossing& Crossing)
	{
		if (Crossing.Seconds >= 0.0)
		{
			Csv.Appendf(TEXT(",%.6f,%.6f,%s"), Crossing.Seconds, Crossing.Transverse, *Crossing.Location.ToString());
		}
		else
		{
			Csv += TEXT(",,,");
		}
	};
	for (const FCornerObservation& Corner : CornerObservations)
	{
		const FASMassNavigationCornerSample& Geometry = Corner.Geometry;
		Csv.Appendf(TEXT("%d,%d,observed,%016llx,%.0f,%s,%s,%s,%s,%s,%s"),
			Corner.Entity.Index, Corner.Entity.SerialNumber, Geometry.CornerId, Geometry.TurnSign,
			*Geometry.Entrance.Center.ToString(), *Geometry.Entrance.Forward.ToString(),
			*Geometry.Turn.Center.ToString(), *Geometry.Turn.Forward.ToString(),
			*Geometry.Exit.Center.ToString(), *Geometry.Exit.Forward.ToString());
		AppendCrossing(Corner.Entrance);
		AppendCrossing(Corner.Turn);
		AppendCrossing(Corner.FirstBodyLimit);
		AppendCrossing(Corner.Exit);
		const bool bOrdered = Corner.Entrance.Seconds >= 0.0 && Corner.Turn.Seconds >= Corner.Entrance.Seconds
			&& Corner.Exit.Seconds >= Corner.Turn.Seconds;
		// Movement limited in the same frame as the turn does not establish a pre-contact turn.
		const bool bPreContactTurn = Corner.Turn.Seconds >= Corner.Entrance.Seconds
			&& Corner.Turn.Frame < Corner.FirstBodyLimit.Frame;
		Csv.Appendf(TEXT(",%d,%d\n"), bOrdered ? 1 : 0, bPreContactTurn ? 1 : 0);
	}
	return Csv;
}

FString FASMassMonsterNavigationBenchmark::FState::WriteBarricadeAttacks(FJsonObject& Out) const
{
	if (!bTracksBarricadeAttacks)
	{
		return {};
	}

	FString Csv = TEXT("attackStartSeconds,entityIndex,entitySerial,targetId,targetGeneration,positionX,positionY,positionZ,")
		TEXT("obbCenterX,obbCenterY,obbHalfExtentX,obbHalfExtentY,obbYawRadians,radiusCm,paddingCm,attackRangeCm,")
		TEXT("distanceCm,limitCm,measured,withinRange\n");
	TSet<FMassEntityHandle> Attackers;
	TSet<FMassEntityHandle> OutOfRangeAttackers;
	int32 UnmeasuredStarts = 0;
	int32 OutOfRangeStarts = 0;
	for (const FBarricadeAttackStart& Start : BarricadeAttackStarts)
	{
		Attackers.Add(Start.Entity);
		if (!Start.IsMeasured())
		{
			++UnmeasuredStarts;
		}
		else if (!Start.IsWithinRange())
		{
			++OutOfRangeStarts;
			OutOfRangeAttackers.Add(Start.Entity);
		}
		Csv.Appendf(TEXT("%.9f,%d,%d,%d,%d,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%d,%d\n"),
			Start.Seconds, Start.Entity.Index, Start.Entity.SerialNumber, Start.Target.Id, Start.Target.Generation,
			Start.Position.X, Start.Position.Y, Start.Position.Z, Start.Obstacle.Center.X, Start.Obstacle.Center.Y,
			Start.Obstacle.BoxHalfExtent.X, Start.Obstacle.BoxHalfExtent.Y, Start.Obstacle.YawRadians, Start.RadiusCm,
			Start.PaddingCm, Start.AttackRangeCm, Start.DistanceCm, Start.LimitCm,
			Start.IsMeasured() ? 1 : 0, Start.IsWithinRange() ? 1 : 0);
	}
	Out.SetNumberField(TEXT("barricadeAttackStarts"), BarricadeAttackStarts.Num());
	Out.SetNumberField(TEXT("barricadeUniqueAttackers"), Attackers.Num());
	Out.SetNumberField(TEXT("barricadeAttackStartsOutOfRange"), OutOfRangeStarts);
	Out.SetNumberField(TEXT("barricadeUniqueAttackersOutOfRange"), OutOfRangeAttackers.Num());
	Out.SetNumberField(TEXT("barricadeAttackStartsUnmeasured"), UnmeasuredStarts);
	Out.SetNumberField(TEXT("barricadeAttackContactAllowanceCm"), BarricadeAttackContactAllowanceCm);
	Out.SetNumberField(TEXT("barricadeFirstAttackStartSeconds"),
		BarricadeAttackStarts.IsEmpty() ? Unobserved : BarricadeAttackStarts[0].Seconds);
	return Csv;
}

FString FASMassMonsterNavigationBenchmark::FState::WriteBarricadeTargets(FJsonObject& Out) const
{
	if (!bTracksBarricadeAttacks)
	{
		return {};
	}

	FString Csv = TEXT("timeSeconds,event,entityIndex,entitySerial,targetId,targetGeneration\n");
	TSet<FMassEntityHandle> PrimarySelectors;
	TSet<FMassEntityHandle> FlowBlockSelectors;
	TSet<FMassEntityHandle> FlowBlockReleases;
	int32 PrimarySelections = 0;
	int32 FlowBlockingSelections = 0;
	int32 FlowBlockingReleases = 0;
	for (const FBarricadeTargetEvent& Row : BarricadeTargetEvents)
	{
		const TCHAR* EventName = TEXT("Unknown");
		switch (Row.Event)
		{
		case EASMassBarricadeTargetEvent::PrimarySelected:
			EventName = TEXT("PrimarySelected");
			PrimarySelectors.Add(Row.Entity);
			++PrimarySelections;
			break;
		case EASMassBarricadeTargetEvent::FlowArrivalSelected:
		case EASMassBarricadeTargetEvent::FlowContactSelected:
			EventName = Row.Event == EASMassBarricadeTargetEvent::FlowArrivalSelected
				? TEXT("FlowArrivalSelected") : TEXT("FlowContactSelected");
			FlowBlockSelectors.Add(Row.Entity);
			++FlowBlockingSelections;
			break;
		case EASMassBarricadeTargetEvent::FlowAttackStallReleased:
			EventName = TEXT("FlowAttackStallReleased");
			FlowBlockReleases.Add(Row.Entity);
			++FlowBlockingReleases;
			break;
		}
		Csv.Appendf(TEXT("%.9f,%s,%d,%d,%d,%d\n"), Row.Seconds, EventName, Row.Entity.Index, Row.Entity.SerialNumber,
			Row.Target.Id, Row.Target.Generation);
	}
	Out.SetBoolField(TEXT("barricadeTargetFixtureResolved"), bResolvedBarricadeFixtureTarget);
	Out.SetNumberField(TEXT("barricadePrimarySelections"), PrimarySelections);
	Out.SetNumberField(TEXT("barricadeUniquePrimarySelectors"), PrimarySelectors.Num());
	Out.SetNumberField(TEXT("barricadeFlowBlockingSelections"), FlowBlockingSelections);
	Out.SetNumberField(TEXT("barricadeUniqueFlowBlockingSelectors"), FlowBlockSelectors.Num());
	Out.SetNumberField(TEXT("barricadeFlowBlockingReleases"), FlowBlockingReleases);
	Out.SetNumberField(TEXT("barricadeUniqueFlowBlockingReleases"), FlowBlockReleases.Num());
	return Csv;
}

bool FASMassMonsterNavigationBenchmark::FState::Write()
{
	if (Frames.IsEmpty() || !IFileManager::Get().MakeDirectory(*Run.OutputDirectory, true))
	{
		return false;
	}
	const auto Out = MakeShared<FJsonObject>();
	Out->SetNumberField(TEXT("schemaVersion"), 1);
	Out->SetStringField(TEXT("condition"), Run.Condition);
	Out->SetStringField(TEXT("capture"), Run.Capture);
	Out->SetStringField(TEXT("map"), World.GetOutermost()->GetName());
	Out->SetStringField(TEXT("entityConfig"), Run.EntityConfig);
	Out->SetStringField(TEXT("navData"), Run.NavData);
	Out->SetStringField(TEXT("worldBehavior"), TEXT("NightAssault"));
	Out->SetBoolField(TEXT("fogDisabled"), Run.bFogDisabled);
	Out->SetBoolField(TEXT("dayNightTimerPaused"), Run.bDayNightTimerPaused);
	Out->SetNumberField(TEXT("arenaYawDegrees"), Run.ArenaYawDegrees);
	Out->SetBoolField(TEXT("arenaMirrored"), Run.bArenaMirrored);
	Out->SetStringField(TEXT("cameraLocation"), Run.CameraLocation.ToString());
	Out->SetStringField(TEXT("cameraRotation"), Run.CameraRotation.ToString());
	Out->SetNumberField(TEXT("cameraFov"), Run.CameraFov);
	Out->SetStringField(TEXT("playerStart"), Run.PlayerStart.ToString());
	Out->SetNumberField(TEXT("netMode"), static_cast<int32>(World.GetNetMode()));
	Out->SetNumberField(TEXT("repeat"), Run.Repeat);
	Out->SetNumberField(TEXT("expectedCount"), Run.ExpectedCount);
	Out->SetNumberField(TEXT("spawnedCount"), Agents.Num());
	Out->SetNumberField(TEXT("spawnBatchSize"), Run.SpawnBatchSize);
	Out->SetNumberField(TEXT("spawnInterval"), Run.SpawnInterval);
	Out->SetNumberField(TEXT("agentRadius"), Run.AgentRadius);
	Out->SetNumberField(TEXT("agentHeight"), Run.AgentHeight);
	Out->SetNumberField(TEXT("navDataRadius"), Run.NavDataRadius);
	Out->SetNumberField(TEXT("navDataHeight"), Run.NavDataHeight);
	Out->SetNumberField(TEXT("navDataMaxSlope"), Run.NavDataMaxSlope);
	Out->SetNumberField(TEXT("cornerWidth"), Run.CornerWidth);
	Out->SetNumberField(TEXT("minimumNavGateWidthCm"), Run.MinimumNavGateWidthCm);
	Out->SetNumberField(TEXT("routeTurnCount"), RouteLegs.IsEmpty() ? (Turn ? 1 : 0) : RouteLegs.Num() - 1);
	Out->SetStringField(TEXT("turnCenter"), Turn ? Turn->ToString() : FString());
	Out->SetStringField(TEXT("secondTurnCenter"), Run.SecondTurnCenter ? Run.SecondTurnCenter->ToString() : FString());
	Out->SetNumberField(TEXT("minDistanceToEngagement"), Run.MinDistanceToEngagement);
	Out->SetNumberField(TEXT("pathRefreshInterval"), Run.PathRefreshInterval);
	Out->SetNumberField(TEXT("targetMoveRepathDistance"), Run.TargetMoveRepathDistance);
	Out->SetNumberField(TEXT("pathRequestBudget"), Budget);
	Out->SetNumberField(TEXT("corridorWidth"), CorridorWidth);
	Out->SetNumberField(TEXT("offsetFromBoundaries"), OffsetFromBoundaries);
	Out->SetNumberField(TEXT("chaseBoundaryInsetScale"), ChaseBoundaryInsetScale);
	Out->SetNumberField(TEXT("playerMaxDisplacement"), PlayerMaxDisplacement);
	Out->SetNumberField(TEXT("playerTravelDistance"), Run.PlayerTravelDistance);
	Out->SetNumberField(TEXT("playerSpeed"), Run.PlayerSpeed);
	Out->SetNumberField(TEXT("frameRateLimit"), Run.FrameRateLimit);
	Out->SetNumberField(TEXT("traceStartSeconds"), Run.TraceStartSeconds);
	Out->SetNumberField(TEXT("traceDurationSeconds"), Run.TraceDurationSeconds);
	Out->SetNumberField(TEXT("observationSeconds"), ObservationEnd);
	Out->SetNumberField(TEXT("lastSampleSeconds"), Frames.Last().End);
	Out->SetNumberField(TEXT("finalSampleGapSeconds"), ObservationEnd - Frames.Last().End);
	Out->SetNumberField(TEXT("minimumQueueAgents"), MinimumQueueAgents);
	Out->SetNumberField(TEXT("queueDepth"), Entrance.QueueDepth);
	Out->SetNumberField(TEXT("queuePlaneOffset"), Entrance.QueuePlaneOffset);
	Out->SetStringField(TEXT("entranceCenter"), Entrance.Center.ToString());
	Out->SetStringField(TEXT("exitCenter"), Exit.Center.ToString());
	Out->SetNumberField(TEXT("entranceHalfWidth"), Entrance.HalfWidth);
	Out->SetNumberField(TEXT("exitHalfWidth"), Exit.HalfWidth);
	Out->SetNumberField(TEXT("gateHalfHeight"), Entrance.HalfHeight);
	Out->SetNumberField(TEXT("progressWindowSeconds"), ProgressWindowSeconds);
	WriteObserved(*Out, TEXT("firstSpawnSeconds"), FirstSpawn);
	WriteObserved(*Out, TEXT("allSpawnSeconds"), AllSpawn);
	WriteObserved(*Out, TEXT("firstEntranceSeconds"), FirstEntrance);
	WriteObserved(*Out, TEXT("firstExitSeconds"), FirstExit);
	WriteObserved(*Out, TEXT("initialPhaseEndSeconds"), AllSpawn >= 0.0 ? AllSpawn + InitialDrainSeconds : Unobserved);
	const double WallSeconds = Frames.Last().WallTime - Frames[0].WallTime;
	WriteObserved(*Out, TEXT("fps"), WallSeconds > 0.0 ? (Frames.Num() - 1) / WallSeconds : Unobserved);
	Out->SetObjectField(TEXT("initial"), PhaseJson(Initial));
	Out->SetObjectField(TEXT("steady"), PhaseJson(Steady));

	TArray<double> SpawnToEntrance;
	TArray<double> EntranceToExit;
	TArray<FArrivalSample> Arrivals;
	Arrivals.Reserve(Agents.Num());
	int32 BuildingSideArrivals = 0;
	int32 Exited = 0;
	int32 EnteredNotExited = 0;
	int32 ExitWithoutEntrance = 0;
	int32 SlotBeforeExit = 0;
	int32 RejectedEntrance = 0;
	int32 RejectedEntranceOutsideWidth = 0;
	int32 WallStationaryAgentCount = 0;
	double StallSeconds = 0.0;
	double BodyContactSeconds = 0.0;
	FString AgentCsv(TEXT("entityIndex,entitySerial,spawnSeconds,entranceSeconds,exitSeconds,stallAgentSeconds,bodyContactAgentSeconds,slotBeforeExit,exitWithoutEntrance,initialDeferredFrames,steadyDeferredFrames,maxAttemptWaitSeconds,maxCanceledWaitSeconds,pendingSeconds,rejectedEntranceX,rejectedEntranceY,rejectedEntranceZ,rejectedExitX,rejectedExitY,rejectedExitZ,rejectedEntranceOutsideWidth,exitLateralCm,wallStationaryAtLeastOneSecond\n"));
	const auto AppendRejectedCrossing = [&AgentCsv](const TOptional<FVector>& Crossing)
	{
		if (Crossing)
		{
			AgentCsv.Appendf(TEXT(",%.3f,%.3f,%.3f"), Crossing->X, Crossing->Y, Crossing->Z);
		}
		else
		{
			AgentCsv += TEXT(",,,");
		}
	};
	for (const auto& Pair : Agents)
	{
		const FAgent& Agent = Pair.Value;
		if (Agent.Entrance >= 0.0)
		{
			SpawnToEntrance.Add(Agent.Entrance - Agent.Spawn);
			EnteredNotExited += Agent.Exit < 0.0 ? 1 : 0;
		}
		if (Agent.Exit >= 0.0)
		{
			++Exited;
			if (!Agent.bExitWithoutEntrance)
			{
				EntranceToExit.Add(Agent.Exit - Agent.Entrance);
				Arrivals.Add({Agent.Exit, Agent.ExitLateral});
				// Reflection flips the side of the exit normal that faces the building.
				const double BuildingSide = Run.bArenaMirrored ? -Agent.ExitLateral : Agent.ExitLateral;
				BuildingSideArrivals += BuildingSide > 0.0 ? 1 : 0;
			}
		}
		ExitWithoutEntrance += Agent.bExitWithoutEntrance ? 1 : 0;
		SlotBeforeExit += Agent.bSlotBeforeExit ? 1 : 0;
		RejectedEntrance += Agent.RejectedEntranceCrossing.IsSet() ? 1 : 0;
		RejectedEntranceOutsideWidth += Agent.bRejectedEntranceOutsideWidth ? 1 : 0;
		WallStationaryAgentCount += Agent.bWallStationaryObserved ? 1 : 0;
		StallSeconds += Agent.StallSeconds;
		BodyContactSeconds += Agent.BodyContactSeconds;
		const double PendingSeconds = Agent.Pending ? FMath::Max(0.0, ObservationEnd - Agent.Pending->Since) : Unobserved;
		AgentCsv.Appendf(TEXT("%d,%d,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%d,%d,%.6f,%.6f,%.6f"), Pair.Key.Index, Pair.Key.SerialNumber,
			Agent.Spawn, Agent.Entrance, Agent.Exit, Agent.StallSeconds, Agent.BodyContactSeconds,
			Agent.bSlotBeforeExit, Agent.bExitWithoutEntrance, Agent.InitialDeferredFrames, Agent.SteadyDeferredFrames,
			Agent.MaxAttemptWaitSeconds, Agent.MaxCanceledWaitSeconds, PendingSeconds);
		AppendRejectedCrossing(Agent.RejectedEntranceCrossing);
		AppendRejectedCrossing(Agent.RejectedExitCrossing);
		AgentCsv.Appendf(TEXT(",%d,"), Agent.bRejectedEntranceOutsideWidth);
		if (Agent.Exit >= 0.0)
		{
			AgentCsv.Appendf(TEXT("%.6f"), Agent.ExitLateral);
		}
		AgentCsv.Appendf(TEXT(",%d\n"), Agent.bWallStationaryObserved ? 1 : 0);
	}
	Out->SetNumberField(TEXT("enteredCount"), SpawnToEntrance.Num());
	Out->SetNumberField(TEXT("exitedCount"), Exited);
	Out->SetNumberField(TEXT("notExitedCount"), Agents.Num() - Exited);
	Out->SetNumberField(TEXT("enteredNotExitedCount"), EnteredNotExited);
	Out->SetNumberField(TEXT("exitWithoutEntranceCount"), ExitWithoutEntrance);
	Out->SetNumberField(TEXT("preExitSlotCount"), SlotBeforeExit);
	Out->SetNumberField(TEXT("rejectedEntranceCount"), RejectedEntrance);
	Out->SetNumberField(TEXT("rejectedEntranceOutsideWidthCount"), RejectedEntranceOutsideWidth);
	Out->SetNumberField(TEXT("preExitStallAgentSeconds"), StallSeconds);
	Out->SetNumberField(TEXT("preExitBodyContactAgentSeconds"), BodyContactSeconds);
	Out->SetNumberField(TEXT("wallStationaryAgentCount"), WallStationaryAgentCount);
	Out->SetNumberField(TEXT("wallStationaryRadiusCm"), StationaryRadiusCm);
	Out->SetNumberField(TEXT("wallStationaryMinSeconds"), StationaryMinSeconds);
	Out->SetObjectField(TEXT("spawnToEntrance"), Distribution(MoveTemp(SpawnToEntrance)));
	Out->SetObjectField(TEXT("entranceToExit"), Distribution(MoveTemp(EntranceToExit)));
	Out->SetNumberField(TEXT("entranceQueueAgentsAtEnd"), Frames.Last().Queue);
	if (Run.SecondTurnCenter)
	{
		Out->SetNumberField(TEXT("buildingSideArrivalCount"), BuildingSideArrivals);
		WriteObserved(*Out, TEXT("buildingSideArrivalFraction"), Arrivals.IsEmpty()
			? Unobserved : static_cast<double>(BuildingSideArrivals) / Arrivals.Num());
	}
	const FPeakArrivalWindow ArrivalPeak = PeakArrivalWindow(MoveTemp(Arrivals), ObservationEnd);
	Out->SetNumberField(TEXT("peakArrivalsPerSecond"), ArrivalPeak.Count);
	WriteObserved(*Out, TEXT("peakArrivalWindowStartSeconds"), ArrivalPeak.StartSeconds);
	WriteObserved(*Out, TEXT("peakArrivalLateralSpanCm"), ArrivalPeak.LateralSpan);

	FString SecondsCsv(TEXT("second,observedSeconds,entered,exited,exitRatePerSecond,queueSeconds,queueExited,queueExitRatePerSecond,peakQueue,eligible,deferred,attempted,findPath,peakPending,steadyDeferred\n"));
	double QueueSeconds = 0.0;
	int32 QueueExited = 0;
	int32 PeakQueue = MinimumQueueAgents - 1;
	int32 PeakSteadyDeferred = 0;
	int32 PeakQueueSecond = INDEX_NONE;
	int32 PeakSteadyDeferredSecond = INDEX_NONE;
	for (int32 Index = 0; Index < Seconds.Num(); ++Index)
	{
		const FSecond& Bucket = Seconds[Index];
		QueueSeconds += Bucket.QueueSeconds;
		QueueExited += Bucket.QueueExited;
		if (Bucket.PeakQueue > PeakQueue)
		{
			PeakQueue = Bucket.PeakQueue;
			PeakQueueSecond = Index;
		}
		if (Bucket.SteadyDeferred > PeakSteadyDeferred)
		{
			PeakSteadyDeferred = Bucket.SteadyDeferred;
			PeakSteadyDeferredSecond = Index;
		}
		const double ExitRate = Bucket.ObservedSeconds > 0.0 ? Bucket.Exited / Bucket.ObservedSeconds : Unobserved;
		const double QueueExitRate = Bucket.QueueSeconds > 0.0 ? Bucket.QueueExited / Bucket.QueueSeconds : Unobserved;
		SecondsCsv.Appendf(TEXT("%d,%.6f,%d,%d,%.6f,%.6f,%d,%.6f,%d,%d,%d,%d,%d,%d,%d\n"),
			Index, Bucket.ObservedSeconds, Bucket.Entered, Bucket.Exited, ExitRate, Bucket.QueueSeconds,
			Bucket.QueueExited, QueueExitRate, Bucket.PeakQueue, Bucket.Requests.Eligible, Bucket.Requests.Deferred,
			Bucket.Requests.Attempted, Bucket.Requests.FindPath, Bucket.PeakPending, Bucket.SteadyDeferred);
	}
	Out->SetNumberField(TEXT("queueSeconds"), QueueSeconds);
	Out->SetNumberField(TEXT("queueExitedCount"), QueueExited);
	WriteObserved(*Out, TEXT("queueExitRatePerSecond"), QueueSeconds > 0.0 ? QueueExited / QueueSeconds : Unobserved);
	WriteObserved(*Out, TEXT("peakQueueSecond"), PeakQueueSecond);
	WriteObserved(*Out, TEXT("peakSteadyDeferredSecond"), PeakSteadyDeferredSecond);

	FString FrameCsv(TEXT("frame,timeSeconds,phase,worldTickMs,frameIntervalMs,spawned,entered,exited,queueAgents,stalled,bodyContact,pressureWait,firstPathWait,noPath,slotOrAttack,hitReaction,deadOrMissing,idle,chase,attack,returnHome,dead,eligible,deferred,attempted,findPath,full,partial,failed,unusableDeferred,pending,pendingMaxSeconds,canceled,canceledMaxSeconds,findPathMs,orderedArrivals,arrivalLateralSpanCm\n"));
	TArray<double> WorldTickTimes;
	int32 MismatchedFrames = 0;
	int32 PeakArrivalsPerFrame = 0;
	double PeakArrivalFrameSpan = Unobserved;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		const FBenchmarkFrame& Row = Frames[Index];
		const FRequestCounts& Requests = Row.Requests;
		const double IntervalMs = Index > 0 ? (Row.WallTime - Frames[Index - 1].WallTime) * 1000.0 : Unobserved;
		const double FrameArrivalSpan = Row.OrderedArrivals > 0 ? Row.ArrivalLateralMax - Row.ArrivalLateralMin : Unobserved;
		if (Row.OrderedArrivals > PeakArrivalsPerFrame
			|| (Row.OrderedArrivals == PeakArrivalsPerFrame && FrameArrivalSpan > PeakArrivalFrameSpan))
		{
			PeakArrivalsPerFrame = Row.OrderedArrivals;
			PeakArrivalFrameSpan = FrameArrivalSpan;
		}
		if (Row.WorldTickMs >= 0.0)
		{
			WorldTickTimes.Add(Row.WorldTickMs);
		}
		const int32 ResultCount = Requests.Results[0] + Requests.Results[1] + Requests.Results[2];
		MismatchedFrames += Requests.Eligible != Requests.Deferred + Requests.Attempted
			|| Requests.Attempted != ResultCount || Requests.FindPath > Requests.Attempted ? 1 : 0;
		FrameCsv.Appendf(TEXT("%d,%.6f,%s,%.6f,%.6f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.6f,%d,%.6f,%.6f,%d,%.6f\n"),
			Index, Row.End, Row.bSteady ? TEXT("steady") : TEXT("initial"), Row.WorldTickMs, IntervalMs, Row.Spawned,
			Row.Entered, Row.Exited, Row.Queue, Row.Stalled, Row.BodyContact, Row.PressureWait, Row.FirstPathWait,
			Row.NoPath, Row.SlotOrAttack, Row.HitReaction, Row.DeadOrMissing, Row.States[0], Row.States[1], Row.States[2],
			Row.States[3], Row.States[4], Requests.Eligible, Requests.Deferred, Requests.Attempted, Requests.FindPath,
			Requests.Results[0], Requests.Results[1], Requests.Results[2], Requests.UnusableDeferred,
			Row.Pending, Row.PendingMax, Row.Canceled, Row.CanceledMax, Requests.FindPathMs,
			Row.OrderedArrivals, FrameArrivalSpan);
	}
	if (WorldTickTimes.Num() > 0)
	{
		const auto Timing = Distribution(MoveTemp(WorldTickTimes));
		Out->SetNumberField(TEXT("worldTickP95Ms"), Timing->GetNumberField(TEXT("p95")));
	}
	Out->SetNumberField(TEXT("frameCount"), Frames.Num());
	Out->SetNumberField(TEXT("peakArrivalsPerFrame"), PeakArrivalsPerFrame);
	WriteObserved(*Out, TEXT("peakArrivalFrameLateralSpanCm"), PeakArrivalFrameSpan);
	Out->SetBoolField(TEXT("frameReconciled"), MismatchedFrames == 0);
	Out->SetNumberField(TEXT("mismatchedFrameCount"), MismatchedFrames);

	FString StationaryCsv;
	FString RearStationaryCsv;
	if (!Run.StationaryCorners.IsEmpty())
	{
		const TCHAR* const StationaryHeader = TEXT("entityIndex,entitySerial,corner,startSeconds,endSeconds,durationSeconds,stillAtEnd,")
			TEXT("anchorX,anchorY,anchorZ,lastX,lastY,lastZ,usableMoveSeconds,noPathSeconds,nonMoveActionSeconds,")
			TEXT("steeringBehindSeconds,noMotionProposedSeconds,bodyLimitedSeconds,controlledSeconds,proposedCm,appliedCm,pathAttempts,")
			TEXT("lastBehavior,lastCachedPathValid,lastShortPathDone,lastHasPrimaryTarget,lastHasRequestedGoal,")
			TEXT("lastStuckTimeSeconds,lastPathRefreshTimeRemaining,lastRequestedGoal,lastMoveTarget,lastDesiredVelocity");
		StationaryCsv = FString(StationaryHeader) + TEXT("\n");
		if (!Run.ObservedCorners.IsEmpty())
		{
			RearStationaryCsv = FString(StationaryHeader) + TEXT(",anchorDistanceToFirstCornerCm,lastDistanceToFirstCornerCm\n");
		}
		TArray<int32> StationaryAtEnd;
		StationaryAtEnd.Init(0, Run.StationaryCorners.Num());
		int32 CornerEpisodeCount = 0;
		int32 RearEpisodeCount = 0;
		int32 RearAtEnd = 0;
		for (const FStationaryEpisode& Episode : StationaryEpisodes)
		{
			const FASMassNavigationMovementSample& Last = Episode.Last;
			FString& Csv = Episode.bRearApproach ? RearStationaryCsv : StationaryCsv;
			const int32 Corner = Episode.bRearApproach ? 1 : Episode.CornerIndex + 1;
			Csv.Appendf(TEXT("%d,%d,%d,%.6f,%.6f,%.6f,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,")
				TEXT("%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.3f,%.3f,%d,%d,%d,%d,%d,%d,%.6f,%.6f,%s,%s,%s"),
				Episode.Entity.Index, Episode.Entity.SerialNumber, Corner,
				Episode.Start, Episode.End, Episode.End - Episode.Start, Episode.bObservedAtEnd ? 1 : 0,
				Episode.Anchor.X, Episode.Anchor.Y, Episode.Anchor.Z, Last.Location.X, Last.Location.Y, Last.Location.Z,
				Episode.UsableMoveSeconds, Episode.NoPathSeconds, Episode.NonMoveActionSeconds, Episode.SteeringBehindSeconds,
				Episode.NoMotionProposedSeconds, Episode.BodyLimitedSeconds, Episode.ControlledSeconds,
				Episode.ProposedCm, Episode.AppliedCm, Episode.PathAttempts,
				static_cast<int32>(Last.Behavior), Last.bCachedPathValid ? 1 : 0, Last.bShortPathDone ? 1 : 0,
				Last.bHasPrimaryTarget ? 1 : 0, Last.bHasRequestedGoal ? 1 : 0,
				Last.StuckTimeSeconds, Last.PathRefreshTimeRemaining,
				*Last.RequestedGoal.ToString(), *Last.MoveTarget.ToString(), *Last.DesiredVelocity.ToString());
			if (Episode.bRearApproach)
			{
				++RearEpisodeCount;
				RearAtEnd += Episode.bObservedAtEnd ? 1 : 0;
				Csv.Appendf(TEXT(",%.6f,%.6f"), FVector::Dist2D(Episode.Anchor, Run.StationaryCorners[0]),
					FVector::Dist2D(Last.Location, Run.StationaryCorners[0]));
			}
			else
			{
				++CornerEpisodeCount;
				StationaryAtEnd[Episode.CornerIndex] += Episode.bObservedAtEnd ? 1 : 0;
			}
			Csv += TEXT("\n");
		}
		TArray<TSharedPtr<FJsonValue>> CornerLocations;
		TArray<TSharedPtr<FJsonValue>> CornerCounts;
		for (int32 Index = 0; Index < Run.StationaryCorners.Num(); ++Index)
		{
			CornerLocations.Add(MakeShared<FJsonValueString>(Run.StationaryCorners[Index].ToString()));
			CornerCounts.Add(MakeShared<FJsonValueNumber>(StationaryAtEnd[Index]));
		}
		Out->SetNumberField(TEXT("stationaryRadiusCm"), StationaryRadiusCm);
		Out->SetNumberField(TEXT("stationaryMinSeconds"), StationaryMinSeconds);
		Out->SetNumberField(TEXT("stationaryCornerRadiusCm"), StationaryCornerRadiusCm);
		Out->SetNumberField(TEXT("stationaryEpisodeCount"), CornerEpisodeCount);
		Out->SetNumberField(TEXT("rearStationaryEpisodeCount"), RearEpisodeCount);
		Out->SetNumberField(TEXT("rearStationaryAtEnd"), RearAtEnd);
		Out->SetArrayField(TEXT("stationaryCorners"), CornerLocations);
		Out->SetArrayField(TEXT("stationaryAtEndByCorner"), CornerCounts);
	}

	const FString CornerTraversalCsv = WriteCornerTraversal(*Out);
	const FString BarricadeAttacksCsv = WriteBarricadeAttacks(*Out);
	const FString BarricadeTargetsCsv = WriteBarricadeTargets(*Out);
	Crowd.WriteSummary(*Out);
	FString SummaryJson;
	const auto Writer = TJsonWriterFactory<>::Create(&SummaryJson);
	if (!FJsonSerializer::Serialize(Out, Writer))
	{
		return false;
	}
	const auto Save = [this](const TCHAR* Name, const FString& Contents)
	{
		return FFileHelper::SaveStringToFile(Contents, *FPaths::Combine(Run.OutputDirectory, Name),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	return Save(TEXT("frames.csv"), FrameCsv) && Save(TEXT("seconds.csv"), SecondsCsv)
		&& Save(TEXT("crowd.csv"), Crowd.Csv)
		&& Save(TEXT("agents.csv"), AgentCsv)
		&& (StationaryCsv.IsEmpty() || Save(TEXT("stationary.csv"), StationaryCsv))
		&& (RearStationaryCsv.IsEmpty() || Save(TEXT("rear-stationary.csv"), RearStationaryCsv))
		&& (CornerTraversalCsv.IsEmpty() || Save(TEXT("corner-traversal.csv"), CornerTraversalCsv))
		&& (BarricadeAttacksCsv.IsEmpty() || Save(TEXT("barricade-attacks.csv"), BarricadeAttacksCsv))
		&& (BarricadeTargetsCsv.IsEmpty() || Save(TEXT("barricade-targets.csv"), BarricadeTargetsCsv))
		&& Save(TEXT("summary.json"), SummaryJson);
}
