#include "Mass/Monster/Processors/ASMassMonsterRangedAttackProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterProjectile.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassActorSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterRangedAttackProcessor)

UASMassMonsterRangedAttackProcessor::UASMassMonsterRangedAttackProcessor()
	: EntityQuery(*this)
{
	// Entity Config에 Processor를 개별 등록하지 않아도 본맵/테스트맵에서 동일하게 실행한다.
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterRangedAttackProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterAttackTimingFragment>(
		EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterRangedRuntimeFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterRangedConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::None);
}

void UASMassMonsterRangedAttackProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterRangedAttackProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterRangedAttackProcessor);

	UWorld* World = GetWorld();
	UASMonsterTargetSubsystem* TargetSubsystem = World
		? World->GetSubsystem<UASMonsterTargetSubsystem>()
		: nullptr;
	if (!World || !TargetSubsystem)
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	// A frame hitch should not turn the spider most of the way around in one rendered frame.
	const float AimDeltaTime = FMath::Clamp(Context.GetDeltaTimeSeconds(), 0.0f, 1.0f / 30.0f);
	EntityQuery.ForEachEntityChunk(Context, [World, TargetSubsystem, CurrentTime, AimDeltaTime](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const TArrayView<FASMassMonsterCombatFragment> Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const auto Timings = Context.GetMutableFragmentView<FASMassMonsterAttackTimingFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const TConstArrayView<FASMassMonsterRuntimeStatsFragment> RuntimeStats = Context.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		const auto Healths = Context.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto RangedRuntimes = Context.GetMutableFragmentView<FASMassMonsterRangedRuntimeFragment>();
		const auto PresentationActors = Context.GetMutableFragmentView<FMassActorFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterRangedConfigFragment& Ranged = Context.GetConstSharedFragment<FASMassMonsterRangedConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			if (Healths[EntityIt].CurrentHealth <= 0.0f || HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.PhaseEndTimeSeconds = CurrentTime;
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				continue;
			}

			FASMassMonsterRangedRuntimeFragment& Runtime = RangedRuntimes[EntityIt];
			FASMassMonsterAttackTimingFragment* Timing = Timings.IsEmpty() ? nullptr : &Timings[EntityIt];
			const FMassEntityHandle Entity = Context.GetEntity(EntityIt);
			FTransform& Transform = Transforms[EntityIt].GetMutableTransform();
			const FVector EntityLocation = Transform.GetLocation();
			if (Combat.AttackState == EASMassMonsterAttackState::Recovering)
			{
				if (CurrentTime < Combat.PhaseEndTimeSeconds)
				{
					continue;
				}
				Combat.AttackState = EASMassMonsterAttackState::Ready;
			}

			if (Combat.AttackState == EASMassMonsterAttackState::Ready)
			{
				if (CurrentTime < Combat.NextAttackTimeSeconds
					|| Behaviors[EntityIt].State != EASMassMonsterState::Attack || !Targets[EntityIt].HasTarget())
				{
					continue;
				}

				FASTargetSnapshot Target;
				if (!TargetSubsystem->ResolveTarget(Targets[EntityIt].GetActiveTarget(), Target)
					|| !Target.bAlive || !Target.bAttackable || !Target.Actor.IsValid()
					|| FVector::DistSquared2D(EntityLocation, Target.Location) > FMath::Square(Config.AttackRange))
				{
					continue;
				}

				const FVector Facing = (Target.Location - EntityLocation).GetSafeNormal2D();
				if (!Facing.IsNearlyZero())
				{
					const float TargetYaw = static_cast<float>(Facing.Rotation().Yaw);
					const float CurrentYaw = static_cast<float>(Transform.Rotator().Yaw);
					const float MaxTurn = Ranged.AimRotationRateDegrees * AimDeltaTime;
					const float NextYaw = FMath::FixedTurn(CurrentYaw, TargetYaw, MaxTurn);
					Transform.SetRotation(FRotator(0.0, NextYaw, 0.0).Quaternion());
					if (FMath::Abs(FMath::FindDeltaAngleDegrees(NextYaw, TargetYaw)) > 0.5f)
					{
						continue;
					}
				}
				Runtime.LockedDirection = (Target.Location - Ranged.GetMuzzleLocation(Transform)).GetSafeNormal();
				if (Runtime.LockedDirection.IsNearlyZero())
				{
					continue;
				}

				if (Timing)
				{
					Timing->Request(Entity, Target.Handle, CurrentTime, Config.InitialAttackJitter, Ranged.Windup);
					continue;
				}
				Combat.BeginAttack(EASMassMonsterAttackState::Windup, CurrentTime, CurrentTime + Ranged.Windup);
			}

			if (Combat.AttackState != EASMassMonsterAttackState::Windup || CurrentTime < Combat.PhaseEndTimeSeconds)
			{
				continue;
			}

			Combat.AttackState = EASMassMonsterAttackState::Recovering;
			Combat.PhaseEndTimeSeconds = CurrentTime + Ranged.Recovery;
			const float Cooldown = Timing
				? ASMassMonsterAttackTiming::GetCooldown(Entity, Combat.AttackSequence, Config.AttackCooldown, Config.AttackCooldownVariance)
				: Config.AttackCooldown;
			Combat.NextAttackTimeSeconds = CurrentTime + Cooldown;

			const FVector SpawnLocation = Ranged.GetMuzzleLocation(Transform);
			const FVector Direction = Runtime.LockedDirection;
			const FTransform SpawnTransform(Direction.Rotation(), SpawnLocation);
			UClass* ProjectileClass = Config.RangedProjectileClass
				? Config.RangedProjectileClass.Get()
				: AASMassMonsterProjectile::StaticClass();
			AASMassMonsterProjectile* Projectile = World->SpawnActorDeferred<AASMassMonsterProjectile>(
				ProjectileClass, SpawnTransform, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (!Projectile)
			{
				continue;
			}

			FASCombatImpactContext ImpactContext;
			ImpactContext.Preset = Config.AttackImpactPreset;
			ImpactContext.HitLocation = SpawnLocation;
			ImpactContext.HitDirection = Direction;
			ImpactContext.Element = Config.Element;
			const float DealtMultiplier = UASElementStatusLibrary::GetMassDamageDealtMultiplier(Context, Entity, CurrentTime);
			const float Damage = (RuntimeStats[EntityIt].AttackPower * Ranged.AttackPowerScale + Ranged.BaseDamage) * DealtMultiplier;
			Projectile->InitializeProjectile(Damage, EntityLocation, Direction,
				Config.RangedProjectileSpeed, Config.RangedProjectileMaxRange, ImpactContext);
			UNiagaraComponent* ChargeVFX = nullptr;
			if (Ranged.ProjectileVFX && !PresentationActors.IsEmpty())
			{
				if (auto* Actor = Cast<AASMassMonsterSkeletalPresentationActor>(PresentationActors[EntityIt].GetMutable()))
				{
					ChargeVFX = Actor->TakeRangedCharge(Combat.AttackSequence);
				}
			}
			Projectile->InitializeRangedPattern(Ranged, ChargeVFX);
			Projectile->FinishSpawning(SpawnTransform);
		}
	});
}
