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
	static bool IsPointWithinSegmentRadius(const FVector& Point, const FVector& Start, const FVector& End, const float Radius)
	{
		const FVector Point2D(Point.X, Point.Y, 0.0f);
		const FVector Start2D(Start.X, Start.Y, 0.0f);
		const FVector End2D(End.X, End.Y, 0.0f);
		return FMath::PointDistToSegmentSquared(Point2D, Start2D, End2D) <= FMath::Square(Radius);
	}

	static void SpawnIndicator(UWorld& World, const FASMassMonsterConfigFragment& Config,
		const FVector& Origin, const FVector& Direction)
	{
		if (!Config.ChargeIndicatorClass || Config.ChargeWindupDuration <= 0.0f)
		{
			return;
		}

		const FVector IndicatorLocation = Origin + Direction * (Config.ChargeDistance * 0.5f);
		const FTransform SpawnTransform(Direction.Rotation(), IndicatorLocation);
		AASMonsterAttackIndicatorActor* Indicator = World.SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			Config.ChargeIndicatorClass, SpawnTransform, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Indicator)
		{
			return;
		}

		Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Rectangle, 0.0f,
			Config.ChargeDistance, Config.ChargeHitRadius * 2.0f, Config.ChargeWindupDuration);
		Indicator->FinishSpawning(SpawnTransform);
		Indicator->SetLifeSpan(Config.ChargeWindupDuration);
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
	const float DeltaTime = Context.GetDeltaTimeSeconds();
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
	EntityQuery.ForEachEntityChunk(Context, [this, World, TargetSubsystem, CurrentTime, DeltaTime, TargetSnapshots](FMassExecutionContext& Context)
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
			FASMassMonsterChargeRuntimeFragment& ChargeRuntime = ChargeRuntimes[EntityIt];
			FTransform& Transform = Transforms[EntityIt].GetMutableTransform();
			const FMassEntityHandle Entity = Context.GetEntity(EntityIt);
			if (HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.AttackState = EASMassMonsterAttackState::Ready;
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

				ChargeRuntime.LockedDirection = Direction;
				ChargeRuntime.DistanceTraveled = 0.0f;
				Combat.BeginAttack(
					EASMassMonsterAttackState::Windup,
					CurrentTime,
					CurrentTime + Config.ChargeWindupDuration);
				HitTargetsByEntity.Remove(Entity);
				Transform.SetRotation(Direction.Rotation().Quaternion());
				ASMassMonsterCharge::SpawnIndicator(*World, Config, Transform.GetLocation(), Direction);
				break;
			}
			case EASMassMonsterAttackState::Windup:
				if (CurrentTime >= Combat.PhaseEndTimeSeconds)
				{
					Combat.PhaseEndTimeSeconds = CurrentTime + Config.ChargeDuration;
					Combat.AttackState = EASMassMonsterAttackState::Executing;
				}
				break;

			case EASMassMonsterAttackState::Executing:
			{
				const float SafeDuration = FMath::Max(0.01f, Config.ChargeDuration);
				const float RemainingDistance = FMath::Max(0.0f, Config.ChargeDistance - ChargeRuntime.DistanceTraveled);
				const float SlowMultiplier = ElementStatuses.IsEmpty() ? 1.0f
					: ElementStatuses[EntityIt].GetMoveSpeedMultiplier(CurrentTime);
				const float StepDistance = FMath::Min(
					Config.ChargeDistance / SafeDuration * DeltaTime * SlowMultiplier, RemainingDistance);
				const FVector Start = Transform.GetLocation();
				const FVector End = Start + ChargeRuntime.LockedDirection * StepDistance;
				Transform.SetLocation(End);
				ChargeRuntime.DistanceTraveled += FVector::Dist2D(Start, End);

				TSet<FASTargetHandle>& HitTargets = HitTargetsByEntity.FindOrAdd(Entity);
				for (const FASTargetSnapshot& Snapshot : TargetSnapshots)
				{
					if (!Snapshot.bAlive || !Snapshot.bAttackable || !Snapshot.Actor.IsValid() || HitTargets.Contains(Snapshot.Handle)
						|| !ASMassMonsterCharge::IsPointWithinSegmentRadius(
							Snapshot.Location, Start, End, Config.ChargeHitRadius))
					{
						continue;
					}

					FASCombatImpactContext ImpactContext;
					ImpactContext.Preset = Config.AttackImpactPreset;
					ImpactContext.HitLocation = Snapshot.Location;
					ImpactContext.HitDirection = ChargeRuntime.LockedDirection;
					ImpactContext.Element = Config.Element;
					const float DealtMultiplier = UASElementStatusLibrary::GetMassDamageDealtMultiplier(
						Context, Entity, CurrentTime);
					AActor* Target = Snapshot.Actor.Get();
					const ASMassMonsterDamage::EApplyResult DamageResult = ASMassMonsterDamage::ApplyToActor(
						Target, RuntimeStats[EntityIt].AttackPower * DealtMultiplier, Start, Snapshot.Location, nullptr, ImpactContext);
					if (AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
						IsValid(Player) && DamageResult != ASMassMonsterDamage::EApplyResult::InvalidTarget)
					{
						Player->ApplyChargeKnockback(ChargeRuntime.LockedDirection, DamageResult == ASMassMonsterDamage::EApplyResult::Applied);
					}
					HitTargets.Add(Snapshot.Handle);
				}

				if (ChargeRuntime.DistanceTraveled >= Config.ChargeDistance
					|| CurrentTime >= Combat.PhaseEndTimeSeconds)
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
