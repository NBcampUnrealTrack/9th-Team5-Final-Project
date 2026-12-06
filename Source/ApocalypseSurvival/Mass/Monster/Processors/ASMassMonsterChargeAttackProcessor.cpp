#include "Mass/Monster/Processors/ASMassMonsterChargeAttackProcessor.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterChargeFragments.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterChargeAttackProcessor)

namespace ASMassMonsterCharge
{
	static void SetSlowSchedule(FASMassMonsterChargeTrajectory& Trajectory, const FASMassElementStatusFragment& Status)
	{
		Trajectory.SlowDuration = static_cast<float>(FMath::Clamp(
			Status.AmmoSlowEndTimeSeconds - Trajectory.LaunchServerTime,
			0.0, static_cast<double>(Trajectory.Duration)));
		Trajectory.SlowMultiplier = Status.GetMoveSpeedMultiplier(Trajectory.LaunchServerTime);
	}

	static bool IsPointWithinSegmentRadius(const FVector& Point, const FVector& Start, const FVector& End, const float Radius)
	{
		const FVector Point2D(Point.X, Point.Y, 0.0f);
		const FVector Start2D(Start.X, Start.Y, 0.0f);
		const FVector End2D(End.X, End.Y, 0.0f);
		return FMath::PointDistToSegmentSquared(Point2D, Start2D, End2D) <= FMath::Square(Radius);
	}

	static AASMonsterAttackIndicatorActor* SpawnIndicator(UWorld& World, const FASMassMonsterConfigFragment& Config,
		const FASMassMonsterChargeTrajectory& Trajectory, const FVector& Direction)
	{
		if (!Config.ChargeIndicatorClass || Config.ChargeWindupDuration <= 0.0f)
		{
			return nullptr;
		}

		const FVector End = Trajectory.GetEndLocation();
		const float Distance = FVector::Dist2D(Trajectory.Origin, End);
		const FVector IndicatorLocation = (Trajectory.Origin + End) * 0.5;
		const FTransform SpawnTransform(Direction.Rotation(), IndicatorLocation);
		AASMonsterAttackIndicatorActor* Indicator = World.SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			Config.ChargeIndicatorClass, SpawnTransform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Indicator)
		{
			return nullptr;
		}

		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f,
			Distance, Config.ChargeHitRadius * 2.0f, Config.ChargeWindupDuration);
		Indicator->FinishSpawning(SpawnTransform);
		Indicator->SetLifeSpan(Config.ChargeWindupDuration);
		return Indicator;
	}
}

UASMassMonsterChargeAttackProcessor::UASMassMonsterChargeAttackProcessor()
	: EntityQuery(*this)
{
	// 자동 등록이 빠지면 Charge 전용 방향 고정·돌진 Transform 갱신이 전혀 실행되지 않는다.
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterNavigationProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterChargeAttackProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterChargeRuntimeFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassElementStatusFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::None);
}

void UASMassMonsterChargeAttackProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterChargeAttackProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterChargeAttackProcessor);

	UWorld* World = GetWorld();
	UASMonsterTargetSubsystem* TargetSubsystem = World ? World->GetSubsystem<UASMonsterTargetSubsystem>() : nullptr;
	if (!World || !TargetSubsystem)
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	TArray<FASTargetSnapshot> TargetSnapshots;
	TargetSubsystem->FindTargetsInRange(FVector::ZeroVector, TNumericLimits<float>::Max(),
		EASMonsterTargetCapability::PrimaryTarget, TargetSnapshots);
	TArray<FASTargetSnapshot> BlockingSnapshots;
	TargetSubsystem->FindTargetsInRange(FVector::ZeroVector, TNumericLimits<float>::Max(),
		EASMonsterTargetCapability::BlockingTarget, BlockingSnapshots);
	for (const FASTargetSnapshot& Snapshot : BlockingSnapshots)
	{
		if (!TargetSnapshots.ContainsByPredicate([&Snapshot](const FASTargetSnapshot& Existing)
			{ return Existing.Handle == Snapshot.Handle; }))
		{
			TargetSnapshots.Add(Snapshot);
		}
	}
	EntityQuery.ForEachEntityChunk(Context, [this, World, TargetSubsystem, CurrentTime, &TargetSnapshots](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const TArrayView<FASMassMonsterCombatFragment> Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const TArrayView<FASMassMonsterChargeRuntimeFragment> ChargeRuntimes =
			Context.GetMutableFragmentView<FASMassMonsterChargeRuntimeFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto ElementStatuses = Context.GetFragmentView<FASMassElementStatusFragment>();
		const TConstArrayView<FASMassMonsterRuntimeStatsFragment> RuntimeStats = Context.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();

		if (Config.AttackPattern != EASMassMonsterAttackPattern::Charge)
		{
			return;
		}
		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			FASMassMonsterChargeRuntimeFragment& Runtime = ChargeRuntimes[EntityIt];
			FASMassMonsterChargeTrajectory& Trajectory = Runtime.Trajectory;
			const FASMassElementStatusFragment* ElementStatus = ElementStatuses.IsEmpty()
				? nullptr : &ElementStatuses[EntityIt];
			FTransform& Transform = Transforms[EntityIt].GetMutableTransform();
			const FMassEntityHandle Entity = Context.GetEntity(EntityIt);
			if (HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				if (AASMonsterAttackIndicatorActor* Indicator = Runtime.Indicator.Get())
				{
					Indicator->Destroy();
					Runtime.Indicator.Reset();
				}
				HitTargetsByEntity.Remove(Entity);
				continue;
			}

			switch (Combat.AttackState)
			{
			case EASMassMonsterAttackState::Ready:
			{
				if (CurrentTime < Combat.NextAttackTimeSeconds)
				{
					Combat.AttackState = EASMassMonsterAttackState::Recovering;
					break;
				}
				if (!Targets[EntityIt].HasTarget()
					|| (Behaviors[EntityIt].State != EASMassMonsterState::Chase
						&& Behaviors[EntityIt].State != EASMassMonsterState::Attack))
				{
					break;
				}
				// Behavior의 Target 갱신 주기보다 최신인 Registry Snapshot을 사용한다.
				// Windup 직전에 오래된 ActiveTarget 위치를 다시 바라보면 텔레그래프와 실제 돌진 방향이 어긋난다.
				FVector ChargeTargetLocation = Targets[EntityIt].GetActiveTargetLocation();
				FASTargetSnapshot LatestSnapshot;
				if (TargetSubsystem->ResolveTarget(Targets[EntityIt].GetActiveTarget(), LatestSnapshot)
					&& LatestSnapshot.bAlive && LatestSnapshot.Actor.IsValid())
				{
					ChargeTargetLocation = LatestSnapshot.Location;
				}

				if (FVector::DistSquared2D(Transform.GetLocation(), ChargeTargetLocation)
					> FMath::Square(Config.AttackRange))
				{
					break;
				}

				const FVector Direction = (ChargeTargetLocation - Transform.GetLocation()).GetSafeNormal2D();
				if (Direction.IsNearlyZero())
				{
					break;
				}

				Trajectory = {};
				Trajectory.Origin = Transform.GetLocation();
				Trajectory.Velocity = Direction * (Config.ChargeDistance / Config.ChargeDuration);
				Trajectory.LaunchServerTime = CurrentTime + Config.ChargeWindupDuration;
				Trajectory.Duration = Config.ChargeDuration;
				Trajectory.MaxDistance = Config.ChargeDistance;
				if (ElementStatus)
				{
					ASMassMonsterCharge::SetSlowSchedule(Trajectory, *ElementStatus);
				}
				Runtime.LaneOrigin = Trajectory.Origin;
				Runtime.LaneEnd = Trajectory.GetEndLocation();
				Runtime.LastMovementSampleTime = Trajectory.LaunchServerTime;
				Combat.BeginAttack(
					EASMassMonsterAttackState::Windup,
					CurrentTime,
					Trajectory.LaunchServerTime);
				HitTargetsByEntity.Remove(Entity);
				Transform.SetRotation(Direction.Rotation().Quaternion());
				Runtime.Indicator = ASMassMonsterCharge::SpawnIndicator(*World, Config, Trajectory, Direction);
				break;
			}
			case EASMassMonsterAttackState::Windup:
				if (CurrentTime < Trajectory.LaunchServerTime)
				{
					if (ElementStatus)
					{
						ASMassMonsterCharge::SetSlowSchedule(Trajectory, *ElementStatus);
						const FVector NewEnd = Trajectory.GetEndLocation();
						if (NewEnd != Runtime.LaneEnd)
						{
							Runtime.LaneEnd = NewEnd;
							if (AASMonsterAttackIndicatorActor* Indicator = Runtime.Indicator.Get())
							{
								Indicator->UpdateRectangleBounds((Runtime.LaneOrigin + NewEnd) * 0.5,
									FVector::Dist2D(Runtime.LaneOrigin, NewEnd));
							}
						}
					}
					break;
				}
				Combat.PhaseEndTimeSeconds = Trajectory.LaunchServerTime + Trajectory.Duration;
				Combat.AttackState = EASMassMonsterAttackState::Executing;
				[[fallthrough]];

			case EASMassMonsterAttackState::Executing:
			{
				const FVector Start = Transform.GetLocation();
				const FVector ChargeDirection = Trajectory.Velocity.GetSafeNormal2D();
				if (ElementStatus)
				{
					const double SampleTime = Runtime.LastMovementSampleTime;
					const double RemainingTime = Combat.PhaseEndTimeSeconds - SampleTime;
					const double PlannedSlowRemaining = FMath::Max(0.0,
						Trajectory.LaunchServerTime + Trajectory.SlowDuration - SampleTime);
					const double ActualSlowRemaining = FMath::Clamp(ElementStatus->AmmoSlowEndTimeSeconds - SampleTime,
						0.0, RemainingTime);
					if (!FMath::IsNearlyEqual(ActualSlowRemaining, PlannedSlowRemaining, UE_KINDA_SMALL_NUMBER)
						|| (ActualSlowRemaining > 0.0 && Trajectory.SlowMultiplier != ElementStatus->AmmoSlowMultiplier))
					{
						// Restart the trajectory at the last simulated point when a new slow changes the plan.
						Trajectory.Origin = Start;
						Trajectory.LaunchServerTime = SampleTime;
						Trajectory.Duration = static_cast<float>(RemainingTime);
						Trajectory.MaxDistance = static_cast<float>(FMath::Max(0.0,
							FVector::DotProduct(Runtime.LaneEnd - Start, ChargeDirection)));
						ASMassMonsterCharge::SetSlowSchedule(Trajectory, *ElementStatus);
					}
				}
				FVector End = Trajectory.GetLocationAtTime(CurrentTime);
				End.Z = Start.Z;
				Transform.SetLocation(End);
				Runtime.LastMovementSampleTime = FMath::Min(CurrentTime, Combat.PhaseEndTimeSeconds);

				TSet<FASTargetHandle>& HitTargets = HitTargetsByEntity.FindOrAdd(Entity);
				for (const FASTargetSnapshot& Snapshot : TargetSnapshots)
				{
					// Clip the rounded ends of the sweep to the rectangle shown by the windup.
					if (!Snapshot.bAlive || !Snapshot.bAttackable || !Snapshot.Actor.IsValid() || HitTargets.Contains(Snapshot.Handle)
						|| FVector::DotProduct(Snapshot.Location - Runtime.LaneOrigin, ChargeDirection) < 0.0
						|| FVector::DotProduct(Snapshot.Location - Runtime.LaneEnd, ChargeDirection) > 0.0
						|| !ASMassMonsterCharge::IsPointWithinSegmentRadius(
							Snapshot.Location, Start, End, Config.ChargeHitRadius))
					{
						continue;
					}

					FASCombatImpactContext ImpactContext;
					ImpactContext.Preset = Config.AttackImpactPreset;
					ImpactContext.HitLocation = Snapshot.Location;
					ImpactContext.HitDirection = ChargeDirection;
					ImpactContext.Element = Config.Element;
					const float DealtMultiplier = UASElementStatusLibrary::GetMassDamageDealtMultiplier(
						Context, Entity, CurrentTime);
					AActor* Target = Snapshot.Actor.Get();
					const ASMassMonsterDamage::EApplyResult DamageResult = ASMassMonsterDamage::ApplyToActor(
						Target, RuntimeStats[EntityIt].AttackPower * DealtMultiplier, Start, Snapshot.Location, nullptr, ImpactContext);
					if (AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
						IsValid(Player) && DamageResult != ASMassMonsterDamage::EApplyResult::InvalidTarget
						&& !Player->ShouldBlockZombieGrabDamage(nullptr))
					{
						Player->ApplyChargeKnockback(ChargeDirection, DamageResult == ASMassMonsterDamage::EApplyResult::Applied);
					}
					HitTargets.Add(Snapshot.Handle);
				}

				if (CurrentTime >= Combat.PhaseEndTimeSeconds
					|| FVector::DistSquared2D(End, Runtime.LaneEnd) <= UE_KINDA_SMALL_NUMBER)
				{
					Combat.NextAttackTimeSeconds = CurrentTime + Config.AttackCooldown;
					Combat.AttackState = EASMassMonsterAttackState::Recovering;
					HitTargetsByEntity.Remove(Entity);
				}
				break;
			}

			case EASMassMonsterAttackState::Recovering:
				if (CurrentTime >= Combat.NextAttackTimeSeconds)
				{
					Combat.AttackState = EASMassMonsterAttackState::Ready;
				}
				break;

			default:
				break;
			}
		}
	});
}
