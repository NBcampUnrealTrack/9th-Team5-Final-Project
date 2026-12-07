#include "Mass/Monster/Processors/ASMassMonsterRangedAttackProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterProjectile.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterChargePresentationSubsystem.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterReviveSupportProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "MassReplicationFragments.h"
#include "Math/RandomStream.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterRangedAttackProcessor)

namespace
{
	struct FAttackCandidate
	{
		FMassEntityHandle Entity;
		double ReadyAt = 0.0;
		double DistanceSquared = 0.0;
		float InitialJitter = 0.0f;
		float Windup = 0.0f;
	};

	void SelectCandidate(TMap<FASTargetHandle, FAttackCandidate>& Candidates, const FASTargetHandle Target,
		const FAttackCandidate& Candidate)
	{
		FAttackCandidate& Best = Candidates.FindOrAdd(Target);
		if (!Best.Entity.IsSet() || Candidate.ReadyAt < Best.ReadyAt
			|| (Candidate.ReadyAt == Best.ReadyAt && (Candidate.DistanceSquared < Best.DistanceSquared
				|| (Candidate.DistanceSquared == Best.DistanceSquared && Candidate.Entity.Index < Best.Entity.Index))))
		{
			Best = Candidate;
		}
	}

	float GetIrregularShotGap(const FMassEntityHandle Entity, const uint8 AttackSequence)
	{
		const uint32 Seed = HashCombineFast(GetTypeHash(Entity), static_cast<uint32>(AttackSequence) + 0x53a17u);
		FRandomStream Random(static_cast<int32>(Seed));
		return Random.FRandRange(0.025f, 0.115f);
	}
}

bool UASMassMonsterRangedAttackProcessor::FShotWindow::CanTakeTurn(const double Now) const
{
	return Now >= NextTurnAt && (Times.Num() < MaxShotsInWindow || Now >= Times[0] + ShotWindowSeconds);
}

bool UASMassMonsterRangedAttackProcessor::FShotWindow::IsExpired(const double Now) const
{
	return Times.IsEmpty() || Now >= Times.Last() + ShotWindowSeconds;
}

void UASMassMonsterRangedAttackProcessor::FShotWindow::Record(const double Now, const float Gap)
{
	if (Times.Num() == MaxShotsInWindow)
	{
		Times.RemoveAt(0, 1, EAllowShrinking::No);
	}
	Times.Add(Now);
	NextTurnAt = Now + Gap;
}

UASMassMonsterRangedAttackProcessor::UASMassMonsterRangedAttackProcessor()
	: EntityQuery(*this)
{
	// Entity Config에 Processor를 개별 등록하지 않아도 본맵/테스트맵에서 동일하게 실행한다.
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterReviveSupportProcessor::StaticClass()->GetFName());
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
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly,
		EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterRangedRuntimeFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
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
	for (auto It = TargetShotWindows.CreateIterator(); It; ++It)
	{
		if (It.Value().Windups.IsExpired(CurrentTime) && It.Value().Shots.IsExpired(CurrentTime))
		{
			It.RemoveCurrent();
		}
	}

	TMap<FASTargetHandle, FAttackCandidate> WindupCandidates;
	TMap<FASTargetHandle, FAttackCandidate> ShotCandidates;
	EntityQuery.ForEachEntityChunk(Context,
		[this, TargetSubsystem, CurrentTime, AimDeltaTime, &WindupCandidates, &ShotCandidates](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const TArrayView<FASMassMonsterCombatFragment> Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Healths = Context.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Visuals = Context.GetFragmentView<FASMassMonsterVisualStateFragment>();
		const auto RangedRuntimes = Context.GetMutableFragmentView<FASMassMonsterRangedRuntimeFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterRangedConfigFragment& Ranged = Context.GetConstSharedFragment<FASMassMonsterRangedConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			FASMassMonsterRangedRuntimeFragment& Runtime = RangedRuntimes[EntityIt];
			if (!Visuals.IsEmpty() && Visuals[EntityIt].State == EASMassMonsterVisualState::Casting)
			{
				Runtime = {};
				continue;
			}
			if (Healths[EntityIt].CurrentHealth <= 0.0f || Healths[EntityIt].bIncapacitated
				|| HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.PhaseEndTimeSeconds = CurrentTime;
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				Runtime = FASMassMonsterRangedRuntimeFragment{};
				continue;
			}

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
					Runtime = FASMassMonsterRangedRuntimeFragment{};
					continue;
				}

				FASTargetSnapshot Target;
				if (!TargetSubsystem->ResolveTarget(Targets[EntityIt].GetActiveTarget(), Target)
					|| !Target.bAlive || !Target.bAttackable || !Target.Actor.IsValid()
					|| FVector::DistSquared2D(EntityLocation, Target.Location) > FMath::Square(Config.AttackRange))
				{
					Runtime = FASMassMonsterRangedRuntimeFragment{};
					continue;
				}

				if (Runtime.Target != Target.Handle || Runtime.WaitingSince < 0.0)
				{
					Runtime.Target = Target.Handle;
					Runtime.WaitingSince = CurrentTime;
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

				SelectCandidate(WindupCandidates, Target.Handle,
					{Entity, Runtime.WaitingSince, FVector::DistSquared2D(EntityLocation, Target.Location),
						Config.InitialAttackJitter, Ranged.Windup});
				continue;
			}

			if (Combat.AttackState != EASMassMonsterAttackState::Windup)
			{
				continue;
			}

			FASTargetSnapshot Target;
			if (!TargetSubsystem->ResolveTarget(Runtime.Target, Target) || !Target.bAlive || !Target.Actor.IsValid())
			{
				Combat.PhaseEndTimeSeconds = CurrentTime;
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				Runtime = FASMassMonsterRangedRuntimeFragment{};
				continue;
			}

			FTargetShotWindows& Windows = TargetShotWindows.FindOrAdd(Runtime.Target);
			if (Runtime.WaitingSince >= 0.0)
			{
				// Record the windup once, after its attack actually starts.
				Windows.Windups.Record(Combat.AttackStartTimeSeconds, GetIrregularShotGap(Entity, Combat.AttackSequence));
				Runtime.WaitingSince = -1.0;
			}
			if (CurrentTime >= Combat.PhaseEndTimeSeconds && Windows.Shots.CanTakeTurn(CurrentTime))
			{
				SelectCandidate(ShotCandidates, Runtime.Target, {Entity, Combat.PhaseEndTimeSeconds});
			}
		}
	});

	// Stagger windups ahead of the shot window. Several spiders can be charging for the same target.
	for (const auto& Pair : WindupCandidates)
	{
		const FTargetShotWindows* Windows = TargetShotWindows.Find(Pair.Key);
		if (Windows && !Windows->Windups.CanTakeTurn(CurrentTime))
		{
			continue;
		}
		const FAttackCandidate& Candidate = Pair.Value;
		if (auto* Timing = EntityManager.GetFragmentDataPtr<FASMassMonsterAttackTimingFragment>(Candidate.Entity))
		{
			Timing->Request(Candidate.Entity, Pair.Key, CurrentTime, Candidate.InitialJitter, Candidate.Windup);
		}
		else
		{
			auto& Combat = EntityManager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Candidate.Entity);
			Combat.BeginAttack(EASMassMonsterAttackState::Windup, CurrentTime, CurrentTime + Candidate.Windup);
		}
	}

	if (ShotCandidates.IsEmpty())
	{
		return;
	}

	UASMassMonsterChargePresentationSubsystem* Charges = World->IsNetMode(NM_DedicatedServer)
		? nullptr : World->GetSubsystem<UASMassMonsterChargePresentationSubsystem>();
	EntityQuery.ForEachEntityChunk(Context, [this, World, Charges, CurrentTime, &ShotCandidates](FMassExecutionContext& Context)
	{
		const auto Transforms = Context.GetFragmentView<FTransformFragment>();
		const auto Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const auto Timings = Context.GetFragmentView<FASMassMonsterAttackTimingFragment>();
		const auto RuntimeStats = Context.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		const auto RangedRuntimes = Context.GetMutableFragmentView<FASMassMonsterRangedRuntimeFragment>();
		const auto NetworkIds = Context.GetFragmentView<FMassNetworkIDFragment>();
		const auto& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const auto& Ranged = Context.GetConstSharedFragment<FASMassMonsterRangedConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			if (Combat.AttackState != EASMassMonsterAttackState::Windup)
			{
				continue;
			}
			FASMassMonsterRangedRuntimeFragment& Runtime = RangedRuntimes[EntityIt];
			const FMassEntityHandle Entity = Context.GetEntity(EntityIt);
			const FAttackCandidate* Candidate = ShotCandidates.Find(Runtime.Target);
			if (!Candidate || Candidate->Entity != Entity)
			{
				continue;
			}

			Combat.AttackState = EASMassMonsterAttackState::Recovering;
			Combat.PhaseEndTimeSeconds = CurrentTime + Ranged.Recovery;
			const float Cooldown = !Timings.IsEmpty()
				? ASMassMonsterAttackTiming::GetCooldown(Entity, Combat.AttackSequence, Config.AttackCooldown, Config.AttackCooldownVariance)
				: Config.AttackCooldown;
			Combat.NextAttackTimeSeconds = CurrentTime + Cooldown;

			const FTransform& Transform = Transforms[EntityIt].GetTransform();
			const FVector SpawnLocation = Ranged.GetMuzzleLocation(Transform);
			const FVector Direction = Runtime.LockedDirection;
			const FASTargetHandle ShotTarget = Runtime.Target;
			Runtime = FASMassMonsterRangedRuntimeFragment{};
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
			Projectile->InitializeProjectile(Damage, Transform.GetLocation(), Direction,
				Config.RangedProjectileSpeed, Config.RangedProjectileMaxRange, ImpactContext);
			const FMassNetworkID Shooter = NetworkIds.IsEmpty() ? FMassNetworkID() : NetworkIds[EntityIt].NetID;
			const float AttackStartTime = static_cast<float>(Combat.AttackStartTimeSeconds);
			UNiagaraComponent* ChargeVFX = Charges && Ranged.ProjectileVFX
				? Charges->TakeCharge(Entity, Combat.AttackSequence, AttackStartTime) : nullptr;
			Projectile->InitializeRangedPattern(Ranged, ChargeVFX, Shooter, Combat.AttackSequence, AttackStartTime);
			Projectile->FinishSpawning(SpawnTransform);
			if (Config.AudioProfile && Config.AudioProfile->AttackSound)
			{
				++Combat.AudioAttackSequence;
				Config.AudioProfile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::Attack, Transform.GetLocation());
			}
			TargetShotWindows.FindChecked(ShotTarget).Shots.Record(CurrentTime,
				GetIrregularShotGap(Entity, Combat.AttackSequence));
		}
	});
}
