#include "Mass/Monster/Crowd/ASMassCrowdSolverProcessor.h"

#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdFragments.h"
#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdSolver.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterSummonFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterEngagementSubsystem.h"
#include "Mass/Monster/Testing/ASMassMonsterNavigationBenchmark.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "MassNavigationFragments.h"
#include "MassNavMeshNavigationFragments.h"
#include "Movement/MassMovementProcessors.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassCrowdSolverProcessor)

CSV_DEFINE_STAT_GLOBAL(ASMassCrowdSolver);

namespace
{
	struct FSolverAgent
	{
		FMassEntityHandle Entity;
		FVector Start;
		bool bHasMovementStart = false;
	};

	uint64 SolverId(FMassEntityHandle Entity)
	{
		return (static_cast<uint64>(static_cast<uint32>(Entity.Index)) << 32)
			| static_cast<uint32>(Entity.SerialNumber);
	}

	FVector SolverLocation(const FVector2D& Point, double Z)
	{
		return FVector(Point.X, Point.Y, Z);
	}

	TOptional<FVector2D> ClampToNavigation(const ARecastNavMesh& Mesh, const FVector2D& Start,
		const FVector2D& Target, double Z)
	{
		FVector Hit;
		const FVector TraceStart = SolverLocation(Start, Z);
		const FVector TraceEnd = SolverLocation(Target, Z);
		if (!Mesh.Raycast(TraceStart, TraceEnd, Hit, Mesh.GetDefaultQueryFilter()))
		{
			return Target;
		}

		const FVector2D Delta = Target - Start;
		const double Distance = Delta.Size();
		if (Distance <= UE_SMALL_NUMBER)
		{
			return Start;
		}
		const FVector2D Direction = Delta / Distance;
		const double HitDistance = FVector2D::DotProduct(FVector2D(Hit) - Start, Direction);
		return Start + Direction * FMath::Clamp(HitDistance - 1.0, 0.0, Distance);
	}

	bool IsStaticWalkable(const UASMassCrowdFieldSubsystem& Fields, const ARecastNavMesh* Mesh,
		const FASCrowdSolverBody& Body, const FVector2D& Point, double ProjectionHeight)
	{
		if (Fields.FindSolverFieldAt(Body.Target, Point))
		{
			return Fields.IsSolverCellWalkable(Point);
		}

		FNavLocation Projected;
		return Mesh && Mesh->ProjectPoint(SolverLocation(Point, Body.Z), Projected,
			FVector(1.0, 1.0, ProjectionHeight), Mesh->GetDefaultQueryFilter())
			&& FVector2D(Projected.Location).Equals(Point, 0.05);
	}

	FASCrowdSolverQueries MakeSolverQueries(const UASMassCrowdFieldSubsystem& Fields,
		const ARecastNavMesh* Mesh, const UASMassCrowdSettings& Settings)
	{
		const double CellSize = FMath::Max(1.0f, Settings.CellSize);
		const double ProjectionHeight = FMath::Max(1.0f, Settings.PlaneToleranceCm);
		FASCrowdSolverQueries Queries;
		Queries.IsStaticWalkable = [&Fields, Mesh, ProjectionHeight](const FASCrowdSolverBody& Body, const FVector2D& Point)
		{
			return IsStaticWalkable(Fields, Mesh, Body, Point, ProjectionHeight);
		};
		Queries.ClampStatic = [&Fields, Mesh, CellSize, ProjectionHeight](
			const FASCrowdSolverBody& Body, const FVector2D& End) -> TOptional<FVector2D>
		{
			const auto IsWalkable = [&](const FVector2D& Point)
			{
				return IsStaticWalkable(Fields, Mesh, Body, Point, ProjectionHeight);
			};
			if (Fields.FindSolverFieldAt(Body.Target, Body.Start) && Fields.FindSolverFieldAt(Body.Target, End))
			{
				return ASMassCrowd::ClampWalkableSegment(Body.Start, End, CellSize, IsWalkable);
			}
			if (!Mesh)
			{
				return {};
			}

			// Recover a stale start within one cell before the outside-field raycast.
			const TOptional<FVector2D> Start = ASMassCrowd::FindWalkableSolverStart(Body.Start, CellSize, IsWalkable);
			return Start ? ClampToNavigation(*Mesh, Start.GetValue(), End, Body.Z) : TOptional<FVector2D>();
		};
		Queries.SampleTimeToGoal = [&Fields](const FASCrowdSolverBody& Body, const FVector2D& Point)
		{
			return Fields.SampleSolverTimeToGoal(Body.Target, Point);
		};
		return Queries;
	}

	void RecordMovement(FASMassMonsterNavigationBenchmark& Benchmark, const UWorld& World,
		FMassEntityManager& Manager, const FSolverAgent& Agent, const FASCrowdSolverBody& Body,
		const FVector& Location, double Now)
	{
		const auto* Behavior = Manager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Agent.Entity);
		const auto* Target = Manager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Agent.Entity);
		const auto* Navigation = Manager.GetFragmentDataPtr<FASMassMonsterNavigationFragment>(Agent.Entity);
		const auto* Desired = Manager.GetFragmentDataPtr<FMassDesiredMovementFragment>(Agent.Entity);
		const auto* Move = Manager.GetFragmentDataPtr<FMassMoveTargetFragment>(Agent.Entity);
		const auto* CachedPath = Manager.GetFragmentDataPtr<FMassNavMeshCachedPathFragment>(Agent.Entity);
		const auto* ShortPath = Manager.GetFragmentDataPtr<FMassNavMeshShortPathFragment>(Agent.Entity);
		const auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Agent.Entity);
		const auto& Hit = Manager.GetFragmentDataChecked<FASMassMonsterHitReactionFragment>(Agent.Entity);
		const auto* Engagement = World.GetSubsystem<UASMassMonsterEngagementSubsystem>();
		const auto* Goal = Engagement && Target ? Engagement->FindGoal(Agent.Entity, Target->GetActiveTarget()) : nullptr;

		FASMassNavigationMovementSample Sample;
		Sample.Location = Location;
		Sample.Start = Agent.Start;
		Sample.Proposed = SolverLocation(Body.Proposed, Location.Z);
		Sample.Radius = Body.Radius;
		Sample.bHasMovementStart = Agent.bHasMovementStart;
		Sample.DesiredVelocity = Desired ? Desired->DesiredVelocity : FVector::ZeroVector;
		Sample.MoveTarget = Move ? Move->Center : Location;
		Sample.RequestedGoal = Navigation ? Navigation->LastRequestedGoal : Location;
		Sample.bHasRequestedGoal = Navigation && Navigation->bHasRequestedGoal;
		Sample.StuckTimeSeconds = Navigation ? Navigation->StuckTimeSeconds : 0.0f;
		Sample.PathRefreshTimeRemaining = Navigation ? Navigation->PathRefreshTimeRemaining : 0.0f;
		Sample.bSteeringFallingBehind = Move && Move->bSteeringFallingBehind;
		Sample.bBodyContact = Body.bBodyContact;
		Sample.bStaticContact = Body.bStaticContact;
		Sample.bCachedPathValid = CachedPath && CachedPath->NavPath.IsValid() && CachedPath->NavPath->IsValid();
		Sample.bShortPathDone = ShortPath && ShortPath->IsDone();
		Sample.bUsablePath = Body.bFlow || (Sample.bCachedPathValid && ShortPath && !Sample.bShortPathDone);
		Sample.bWantsMove = Move && Move->GetCurrentAction() == EMassMovementAction::Move
			&& Move->DesiredSpeed.Get() > UE_SMALL_NUMBER;
		Sample.bHasSlot = Goal && Goal->HasSlot();
		Sample.bPressureWait = Goal && !Sample.bHasSlot && !Sample.bWantsMove
			&& FVector::DistSquared2D(Location, Goal->Location) <= FMath::Square(20.0)
			&& FMath::Abs(Location.Z - Goal->Location.Z) <= 60.0;
		Sample.bHasPrimaryTarget = Target && Target->HasPrimaryTarget();
		Sample.bHasBlockingTarget = Target && Target->HasBlockingTarget();
		Sample.Behavior = Behavior ? Behavior->State : EASMassMonsterState::Idle;
		Sample.bHoldingOrAttacking = Sample.Behavior == EASMassMonsterState::Attack
			|| Combat.AttackState != EASMassMonsterAttackState::Ready;
		Sample.bHit = Hit.IsControlActive(Now);
		Benchmark.RecordMovement(Agent.Entity, Sample);
	}
}

UASMassCrowdSolverProcessor::UASMassCrowdSolverProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Movement;
	ExecutionOrder.ExecuteAfter.Add(UMassApplyMovementProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterActorSeparationProcessor::StaticClass()->GetFName());
}

void UASMassCrowdSolverProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentHeightFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterNavigationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCrowdFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterModifierFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterSummonRuntimeFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassDesiredMovementFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassMoveTargetFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassNavMeshCachedPathFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassNavMeshShortPathFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassElementStatusFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterProneTraversalConfigFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FMassMovementParameters>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassCrowdSolverProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = Context.GetWorld();
	const auto* Fields = World ? World->GetSubsystem<UASMassCrowdFieldSubsystem>() : nullptr;
	if (!Fields)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassCrowdSolverProcessor);
	TArray<FASCrowdSolverBody> Bodies;
	TArray<FSolverAgent> Agents;
	TArray<ASMassMonsterBodyCollision::FBody> StandingReservations;
	FASCrowdFrameStats Stats;
	const auto& Settings = *GetDefault<UASMassCrowdSettings>();
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const double Now = World->GetTimeSeconds();
	const double LowLodDistanceSquared = FMath::Square(Settings.SolverLowLodDistanceCm);
	FASMassMonsterNavigationBenchmark* Benchmark = FASMassMonsterNavigationBenchmark::Find(World);
	int32 FirstMonster = 0;

	{
		CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassCrowdSolver);
		const double StartedAt = FPlatformTime::Seconds();
		TArray<FVector2D, TInlineAllocator<4>> PlayerLocations;
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const auto* Controller = It->Get();
			const auto* Player = Controller ? Cast<AASPlayerCharacter>(Controller->GetPawn()) : nullptr;
			const auto* Capsule = Player ? Player->GetCapsuleComponent() : nullptr;
			if (!Capsule)
			{
				continue;
			}
			const FVector Location = Capsule->GetComponentLocation();
			PlayerLocations.Add(FVector2D(Location));
			if (!Player->GetActorEnableCollision() || !Capsule->IsQueryCollisionEnabled()
				|| Capsule->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
			{
				continue;
			}
			FASCrowdSolverBody& Body = Bodies.AddDefaulted_GetRef();
			Body.Start = Body.Proposed = FVector2D(Location);
			Body.Z = static_cast<float>(Location.Z);
			Body.Radius = Body.PairRadius = Capsule->GetScaledCapsuleRadius();
			Body.StableId = (uint64(1) << 63) | Player->GetUniqueID();
			Body.bPairFixed = Body.bObstacleExempt = true;
			Body.bPlayer = true;
			Body.bReportStats = false;
		}

		// Keep the monster rows contiguous, in the same order used for transform writes.
		FirstMonster = Bodies.Num();
		EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
		{
			const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
			const auto Radii = Chunk.GetFragmentView<FAgentRadiusFragment>();
			const auto Heights = Chunk.GetFragmentView<FAgentHeightFragment>();
			const auto Health = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
			const auto VisualStates = Chunk.GetFragmentView<FASMassMonsterVisualStateFragment>();
			const auto Behaviors = Chunk.GetFragmentView<FASMassMonsterBehaviorFragment>();
			const auto Combats = Chunk.GetFragmentView<FASMassMonsterCombatFragment>();
			const auto Hits = Chunk.GetFragmentView<FASMassMonsterHitReactionFragment>();
			const auto Navigation = Chunk.GetFragmentView<FASMassMonsterNavigationFragment>();
			const auto Crowds = Chunk.GetFragmentView<FASMassMonsterCrowdFragment>();
			const auto Targets = Chunk.GetFragmentView<FASMassMonsterTargetFragment>();
			const auto RuntimeStats = Chunk.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
			const auto Modifiers = Chunk.GetFragmentView<FASMassMonsterModifierFragment>();
			const auto ElementStatuses = Chunk.GetFragmentView<FASMassElementStatusFragment>();
			const auto Summons = Chunk.GetFragmentView<FASMassMonsterSummonRuntimeFragment>();
			const auto Desired = Chunk.GetFragmentView<FMassDesiredMovementFragment>();
			const auto* MoveParams = Chunk.GetConstSharedFragmentPtr<FMassMovementParameters>();
			const auto* ProneProfile = Chunk.GetConstSharedFragmentPtr<FASMassMonsterProneTraversalConfigFragment>();
			const auto Pattern = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>().AttackPattern;
			for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
			{
				const auto* Visual = VisualStates.IsEmpty() ? nullptr : &VisualStates[It];
				if (Health[It].CurrentHealth <= 0.0f || Behaviors[It].State == EASMassMonsterState::Dead
					|| ASMassMonsterProneTraversal::IsProne(Visual, ProneProfile, Now))
				{
					continue;
				}
				const FMassEntityHandle Entity = Chunk.GetEntity(It);
				const FTransform& Transform = Transforms[It].GetTransform();
				const FVector Proposal = Transform.GetLocation();
				const bool bGettingUp = Visual && Visual->State == EASMassMonsterVisualState::GettingUp;
				const bool bStandingReservation = bGettingUp || (Visual && Visual->State == EASMassMonsterVisualState::Downed);
				const bool bHasStart = !bStandingReservation && Navigation[It].MovementStartFrame == GFrameCounter;
				const FVector Start = bHasStart ? Navigation[It].MovementStart : Proposal;
				Agents.Add({Entity, Start, bHasStart});

				FASCrowdSolverBody& Body = Bodies.AddDefaulted_GetRef();
				Body.Start = FVector2D(Start);
				Body.Proposed = FVector2D(Proposal);
				Body.Z = static_cast<float>(Proposal.Z);
				Body.Radius = FMath::Max(1.0f, Radii[It].Radius);
				Body.Height = Heights.IsEmpty() ? FAgentHeightFragment{}.Height : Heights[It].Height;
				Body.bStandingReservation = bStandingReservation;
				if (bStandingReservation)
				{
					const ASMassMonsterBodyCollision::FBody Standing{Proposal, Body.Radius, Body.Height};
					if (bGettingUp)
					{
						ASMassMonsterProneTraversal::ForEachStandingReservation(Standing, Transform, ProneProfile,
							[&StandingReservations](const ASMassMonsterBodyCollision::FBody& Reservation)
						{
							StandingReservations.Add(Reservation);
						});
					}
					else
					{
						StandingReservations.Add(Standing);
					}
				}
				const auto* Crowd = Crowds.IsEmpty() ? nullptr : &Crowds[It];
				const bool bIncapacitated = Health[It].bIncapacitated;
				Body.bFlow = Crowd && Crowd->bFlowActive;
				Body.PairRadius = !bIncapacitated && Crowd && Crowd->SqueezeRemainingSeconds > 0.0f
					? Body.Radius * 0.8f : Body.Radius;
				if (Body.bFlow)
				{
					Body.FlowDirection = FVector2D(Crowd->FlowDirection);
				}
				Body.Target = Body.bFlow ? Crowd->FieldTarget
					: (Targets.IsEmpty() ? FASTargetHandle{} : Targets[It].GetActiveTarget());
				const float MoveSpeed = RuntimeStats.IsEmpty() ? 0.0f : RuntimeStats[It].MoveSpeed;
				const float SpeedFactor = Modifiers.IsEmpty() ? 1.0f : FMath::Max(1.0f, Modifiers[It].MoveSpeedMultiplier);
				const float SlowMultiplier = ElementStatuses.IsEmpty() ? 1.0f : ElementStatuses[It].GetMoveSpeedMultiplier(Now);
				Body.ChaseSpeed = FMath::Min3(MoveSpeed * SpeedFactor,
					Desired.IsEmpty() ? TNumericLimits<float>::Max() : Desired[It].DesiredMaxSpeedOverride,
					MoveParams ? MoveParams->MaxSpeed : TNumericLimits<float>::Max()) * SlowMultiplier;
				Body.StableId = SolverId(Entity);
				// Match ActorSeparation's exclusion. Melee locks still get the obstacle and wall checks.
				Body.bObstacleExempt = bIncapacitated || Hits[It].IsControlActive(Now)
					|| (Pattern == EASMassMonsterAttackPattern::Charge
						&& (Combats[It].AttackState == EASMassMonsterAttackState::Windup
							|| Combats[It].AttackState == EASMassMonsterAttackState::Executing))
					|| (Pattern == EASMassMonsterAttackPattern::RangedProjectile
						&& ASMassMonsterRanged::IsMovementLocked(Combats[It], Now));
				const bool bUsesMelee = ASMassMonsterUsesPrimaryMelee(Pattern)
					|| (!Summons.IsEmpty() && Summons[It].bUseFallbackMelee);
				Body.bPairFixed = Body.bObstacleExempt
					|| (bUsesMelee && ASMassMonsterMelee::IsMovementLocked(Combats[It], Now));
				const bool bNearPlayer = PlayerLocations.ContainsByPredicate([&](const FVector2D& Player)
				{
					return FVector2D::DistSquared(Player, Body.Proposed) <= LowLodDistanceSquared;
				});
				if (!bNearPlayer && !Fields->FindSolverFieldAt(Body.Target, Body.Proposed))
				{
					Body.PairIterations = GFrameCounter % 3 == static_cast<uint32>(Entity.Index) % 3 ? 1 : 0;
				}
			}
		});

		const auto Queries = MakeSolverQueries(*Fields, ASMassCrowdNavMeshBaker::FindNavMesh(*World), Settings);
		const float Padding = GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding();
		ASMassCrowd::SolveBodies(Bodies, Fields->GetSolverObstacles(), Queries, Settings, DeltaTime, Padding, Stats,
			true, PlayerLocations, StandingReservations);
		for (int32 Index = 0; Index < Agents.Num(); ++Index)
		{
			const FSolverAgent& Agent = Agents[Index];
			const FASCrowdSolverBody& Body = Bodies[FirstMonster + Index];
			if (Body.Position.Equals(Body.Proposed, UE_SMALL_NUMBER))
			{
				continue;
			}
			FTransform& Transform = EntityManager.GetFragmentDataChecked<FTransformFragment>(Agent.Entity).GetMutableTransform();
			Transform.SetLocation(SolverLocation(Body.Position, Transform.GetLocation().Z));
			if (auto* Velocity = EntityManager.GetFragmentDataPtr<FMassVelocityFragment>(Agent.Entity);
				Velocity && DeltaTime > UE_SMALL_NUMBER)
			{
				const FVector2D VelocityXY = (Body.Position - Body.Start) / DeltaTime;
				Velocity->Value.X = VelocityXY.X;
				Velocity->Value.Y = VelocityXY.Y;
			}
		}
		Stats.SolverMs = static_cast<float>((FPlatformTime::Seconds() - StartedAt) * 1000.0);
	}

	if (!Benchmark)
	{
		return;
	}
	Benchmark->RecordCrowdSolverFrame(Stats);
	for (int32 Index = 0; Index < Agents.Num(); ++Index)
	{
		const FSolverAgent& Agent = Agents[Index];
		const FVector Location = EntityManager.GetFragmentDataChecked<FTransformFragment>(Agent.Entity).GetTransform().GetLocation();
		RecordMovement(*Benchmark, *World, EntityManager, Agent, Bodies[FirstMonster + Index], Location, Now);
	}
}
