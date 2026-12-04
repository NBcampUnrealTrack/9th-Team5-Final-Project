#include "Mass/Monster/Processors/ASMassMonsterMeleeAttackProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterSummonFragments.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterEngagementSubsystem.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterMeleeAttackProcessor)

namespace ASMassMonsterMelee
{
	static bool UsesMelee(const FASMassMonsterConfigFragment& Config, const bool bUseFallbackMelee)
	{
		return ASMassMonsterUsesPrimaryMelee(Config.AttackPattern) || bUseFallbackMelee;
	}

	static float GetAttackRange(
		const FASMassMonsterConfigFragment& Config,
		const FASMassMonsterMeleeConfigFragment& MeleeConfig,
		const bool bUseFallbackMelee)
	{
		const float BaseRange = bUseFallbackMelee
			? MeleeConfig.FallbackAttackRange
			: Config.AttackRange;
		return BaseRange + Config.HitRadius;
	}

	static float GetAttackPower(
		const FASMassMonsterMeleeConfigFragment& MeleeConfig,
		const bool bUseFallbackMelee,
		const FASMassMonsterRuntimeStatsFragment& RuntimeStats)
	{
		return bUseFallbackMelee ? MeleeConfig.FallbackAttackPower : RuntimeStats.AttackPower;
	}

	static float GetAttackCooldown(
		const FASMassMonsterConfigFragment& Config,
		const FASMassMonsterMeleeConfigFragment& MeleeConfig,
		const bool bUseFallbackMelee)
	{
		return bUseFallbackMelee ? MeleeConfig.FallbackAttackCooldown : Config.AttackCooldown;
	}

	static FVector TurnToward2D(
		const FVector& CurrentDirection,
		const FVector& DesiredDirection,
		const float MaxDegreesPerSecond,
		const float DeltaTime)
	{
		const FVector SafeDesired = DesiredDirection.GetSafeNormal2D();
		if (SafeDesired.IsNearlyZero())
		{
			return CurrentDirection.GetSafeNormal2D();
		}

		const FVector SafeCurrent = CurrentDirection.GetSafeNormal2D();
		if (SafeCurrent.IsNearlyZero())
		{
			return SafeDesired;
		}

		const float NewYaw = FMath::FixedTurn(
			SafeCurrent.Rotation().Yaw,
			SafeDesired.Rotation().Yaw,
			FMath::Max(0.0f, MaxDegreesPerSecond) * FMath::Max(0.0f, DeltaTime));
		return FRotator(0.0f, NewYaw, 0.0f).Vector();
	}

	static bool IsInsideCone(
		const FASTargetSnapshot& Target,
		const FVector& Origin,
		const FVector& Direction,
		const float Range,
		const float FullAngleDegrees)
	{
		if (!Target.bAlive || !Target.bAttackable || !Target.Actor.IsValid())
		{
			return false;
		}

		return IsPointInsideAttackCone(
			Target.Location,
			Target.HitRadius,
			Origin,
			Direction,
			Range,
			FullAngleDegrees);
	}
}

UASMassMonsterMeleeAttackProcessor::UASMassMonsterMeleeAttackProcessor()
	: EntityQuery(*this)
{
	// DefaultMass.ini 또는 맵별 Processor 설정에 의존하지 않고 모든 게임 월드에서 근접 공격을 등록한다.
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterNavigationProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterMeleeAttackProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterAttackTimingFragment>(
		EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterMeleeRuntimeFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterSummonRuntimeFragment>(
		EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterMeleeConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::None);
}

void UASMassMonsterMeleeAttackProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterMeleeAttackProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterMeleeAttackProcessor);

	UWorld* World = GetWorld();
	UASMonsterTargetSubsystem* TargetSubsystem = World ? World->GetSubsystem<UASMonsterTargetSubsystem>() : nullptr;
	const auto* Engagement = World ? World->GetSubsystem<UASMassMonsterEngagementSubsystem>() : nullptr;
	if (!World || !TargetSubsystem)
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [World, TargetSubsystem, Engagement, CurrentTime, DeltaTime](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetMutableFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const TConstArrayView<FASMassMonsterHealthFragment> Healths = Context.GetFragmentView<FASMassMonsterHealthFragment>();
		const TArrayView<FASMassMonsterCombatFragment> Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const auto Timings = Context.GetMutableFragmentView<FASMassMonsterAttackTimingFragment>();
		const TArrayView<FASMassMonsterMeleeRuntimeFragment> MeleeRuntimes =
			Context.GetMutableFragmentView<FASMassMonsterMeleeRuntimeFragment>();
		const TConstArrayView<FASMassMonsterSummonRuntimeFragment> SummonRuntimes =
			Context.GetFragmentView<FASMassMonsterSummonRuntimeFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const TConstArrayView<FASMassMonsterRuntimeStatsFragment> RuntimeStats = Context.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterMeleeConfigFragment& MeleeConfig =
			Context.GetConstSharedFragment<FASMassMonsterMeleeConfigFragment>();
		const bool bUsesPrimaryMelee = ASMassMonsterUsesPrimaryMelee(Config.AttackPattern);
		const UASMassMonsterAudioProfile* AudioProfile = bUsesPrimaryMelee ? Config.AudioProfile.Get() : nullptr;

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			FASMassMonsterMeleeRuntimeFragment& MeleeRuntime = MeleeRuntimes[EntityIt];
			const bool bUseFallbackMelee = !SummonRuntimes.IsEmpty()
				&& SummonRuntimes[EntityIt].bUseFallbackMelee;
			if (Healths[EntityIt].CurrentHealth <= 0.0f || !ASMassMonsterMelee::UsesMelee(Config, bUseFallbackMelee))
			{
				continue;
			}

			if (Healths[EntityIt].bIncapacitated || HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				Combat.PhaseEndTimeSeconds = 0.0;
				MeleeRuntime.LockedTarget = FASTargetHandle();
				continue;
			}

			FTransform& EntityTransform = Transforms[EntityIt].GetMutableTransform();
			const FVector SourceLocation = EntityTransform.GetLocation();
			const float EffectiveAttackRange = ASMassMonsterMelee::GetAttackRange(
				Config, MeleeConfig, bUseFallbackMelee);
			const FMassEntityHandle Entity = Context.GetEntity(EntityIt);
			FASMassMonsterAttackTimingFragment* Timing = Timings.IsEmpty() ? nullptr : &Timings[EntityIt];

			if (AudioProfile && AudioProfile->AttackSound && !Combat.bMeleeAttackSoundStarted
				&& (Combat.AttackState == EASMassMonsterAttackState::Executing
					|| (Combat.AttackState == EASMassMonsterAttackState::Windup
						&& CurrentTime >= Combat.PhaseEndTimeSeconds - AudioProfile->MeleeAttackSoundLeadTime)))
			{
				Combat.bMeleeAttackSoundStarted = true;
				++Combat.AudioAttackSequence;
				AudioProfile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::Attack, SourceLocation);
			}

			switch (Combat.AttackState)
			{
			case EASMassMonsterAttackState::Ready:
			case EASMassMonsterAttackState::Recovering:
			{
				const bool bCooldownReady = CurrentTime >= Combat.NextAttackTimeSeconds;
				const bool bCanStartAttack = Combat.AttackState == EASMassMonsterAttackState::Ready && bCooldownReady;
				Combat.AttackState = bCooldownReady
					? EASMassMonsterAttackState::Ready : EASMassMonsterAttackState::Recovering;
				if (!bCanStartAttack && (!bUsesPrimaryMelee || CurrentTime < Combat.PhaseEndTimeSeconds))
				{
					break;
				}

				FASMassMonsterBehaviorFragment& Behavior = Behaviors[EntityIt];
				const bool bCanEngageFromChase = bUsesPrimaryMelee && Behavior.State == EASMassMonsterState::Chase;
				if (!Targets[EntityIt].HasTarget()
					|| (Behavior.State != EASMassMonsterState::Attack && !bCanEngageFromChase))
				{
					break;
				}

				FASTargetSnapshot TargetSnapshot;
				if (!TargetSubsystem->ResolveTarget(Targets[EntityIt].GetActiveTarget(), TargetSnapshot)
					|| !TargetSnapshot.bAlive || !TargetSnapshot.bAttackable || !TargetSnapshot.Actor.IsValid())
				{
					break;
				}

				const FVector DesiredDirection = (TargetSnapshot.Location - SourceLocation).GetSafeNormal2D();
				FVector CurrentDirection = EntityTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
				if (bUsesPrimaryMelee)
				{
					const float MaxStartDistance = FMath::Max(0.0f, EffectiveAttackRange)
						+ FMath::Max(0.0f, TargetSnapshot.HitRadius);
					if (!Engagement || FVector::DistSquared2D(SourceLocation, TargetSnapshot.Location)
						> FMath::Square(MaxStartDistance)
						|| !Engagement->IsAttackPathClear(Entity, SourceLocation, TargetSnapshot))
					{
						break;
					}

					// 공격 가능한 자리에서 조준하거나 쿨다운을 기다리는 동안 이동을 멈춘다.
					Behavior.State = EASMassMonsterState::Attack;
					CurrentDirection = ASMassMonsterMelee::TurnToward2D(CurrentDirection, DesiredDirection,
						FMath::Max(180.0f, MeleeConfig.TrackingRotationRateDegrees), DeltaTime);
					EntityTransform.SetRotation(CurrentDirection.Rotation().Quaternion());
					if (!bCanStartAttack
						|| !ASMassMonsterMelee::IsInsideCone(TargetSnapshot, SourceLocation, CurrentDirection,
							EffectiveAttackRange, MeleeConfig.HitAngleDegrees))
					{
						break;
					}
				}
				else if (FVector::DistSquared2D(SourceLocation, TargetSnapshot.Location)
					> FMath::Square(EffectiveAttackRange))
				{
					break;
				}
				MeleeRuntime.AttackOrigin = SourceLocation;
				MeleeRuntime.LockedTarget = TargetSnapshot.Handle;
				MeleeRuntime.LockedDirection = CurrentDirection.IsNearlyZero() ? DesiredDirection : CurrentDirection;
				if (Timing)
				{
					Timing->Request(Entity, TargetSnapshot.Handle, CurrentTime, Config.InitialAttackJitter,
						MeleeConfig.WindupDuration);
					break;
				}
				Combat.BeginAttack(
					MeleeConfig.WindupDuration > 0.0f
						? EASMassMonsterAttackState::Windup
						: EASMassMonsterAttackState::Executing,
					CurrentTime,
					CurrentTime + MeleeConfig.WindupDuration);
				break;
			}

			case EASMassMonsterAttackState::Windup:
			{
				// 플레이어나 장애물과 실제로 겹쳐 밀려난 위치를 공격 원점에 반영한다.
				MeleeRuntime.AttackOrigin = SourceLocation;
				const double DirectionLockTime = Combat.PhaseEndTimeSeconds
					- FMath::Min(MeleeConfig.WindupDuration, MeleeConfig.DirectionLockTimeBeforeHit);
				if (CurrentTime < DirectionLockTime)
				{
					FASTargetSnapshot TargetSnapshot;
					if (TargetSubsystem->ResolveTarget(MeleeRuntime.LockedTarget, TargetSnapshot)
						&& TargetSnapshot.bAlive && TargetSnapshot.bAttackable && TargetSnapshot.Actor.IsValid())
					{
						MeleeRuntime.LockedDirection = ASMassMonsterMelee::TurnToward2D(
							MeleeRuntime.LockedDirection,
							TargetSnapshot.Location - SourceLocation,
							MeleeConfig.TrackingRotationRateDegrees,
							DeltaTime);
						EntityTransform.SetRotation(MeleeRuntime.LockedDirection.Rotation().Quaternion());
					}
				}

				if (CurrentTime < Combat.PhaseEndTimeSeconds)
				{
					break;
				}
				Combat.AttackState = EASMassMonsterAttackState::Executing;
			}
			[[fallthrough]];

			case EASMassMonsterAttackState::Executing:
			{
				MeleeRuntime.AttackOrigin = SourceLocation;
				FASTargetSnapshot Candidate;
				if (TargetSubsystem->ResolveTarget(MeleeRuntime.LockedTarget, Candidate)
					&& ASMassMonsterMelee::IsInsideCone(
						Candidate,
						MeleeRuntime.AttackOrigin,
						MeleeRuntime.LockedDirection,
						EffectiveAttackRange,
						MeleeConfig.HitAngleDegrees)
					&& (!bUsesPrimaryMelee || (Engagement && Engagement->IsAttackPathClear(Entity, SourceLocation, Candidate))))
				{
					FASCombatImpactContext ImpactContext;
					ImpactContext.Preset = Config.AttackImpactPreset;
					ImpactContext.HitLocation = Candidate.Location;
					ImpactContext.HitDirection = MeleeRuntime.LockedDirection;
					ImpactContext.Element = Config.Element;
					const float EffectiveAttackPower = ASMassMonsterMelee::GetAttackPower(
						MeleeConfig, bUseFallbackMelee, RuntimeStats[EntityIt]);
					const float DealtMultiplier = UASElementStatusLibrary::GetMassDamageDealtMultiplier(
						Context, Context.GetEntity(EntityIt), CurrentTime);
					ASMassMonsterDamage::ApplyToActor(
						Candidate.Actor.Get(),
						EffectiveAttackPower * DealtMultiplier,
						MeleeRuntime.AttackOrigin,
						Candidate.Location,
						nullptr,
						ImpactContext);
				}

				const float BaseCooldown = ASMassMonsterMelee::GetAttackCooldown(Config, MeleeConfig, bUseFallbackMelee)
					* Combat.AttackCooldownMultiplier;
				const float Cooldown = Timing
					? ASMassMonsterAttackTiming::GetCooldown(Entity, Combat.AttackSequence, BaseCooldown, Config.AttackCooldownVariance)
					: BaseCooldown;
				Combat.PhaseEndTimeSeconds = CurrentTime + MeleeConfig.RecoveryDuration;
				Combat.NextAttackTimeSeconds = FMath::Max(
					Combat.PhaseEndTimeSeconds,
					CurrentTime + Cooldown);
				Combat.AttackState = EASMassMonsterAttackState::Recovering;
				MeleeRuntime.LockedTarget = FASTargetHandle();
				break;
			}
			}
		}
	});
}
