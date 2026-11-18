#include "Mass/Monster/Processors/ASMassMonsterMeleeAttackProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterSummonFragments.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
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
		return Config.AttackPattern == EASMassMonsterAttackPattern::Melee || bUseFallbackMelee;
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

		const FVector Offset = Target.Location - Origin;
		const float DistanceSquared = Offset.SizeSquared2D();
		const float EffectiveRange = FMath::Max(0.0f, Range) + FMath::Max(0.0f, Target.HitRadius);
		if (DistanceSquared > FMath::Square(EffectiveRange))
		{
			return false;
		}

		if (DistanceSquared <= KINDA_SMALL_NUMBER || FullAngleDegrees >= 360.0f - KINDA_SMALL_NUMBER)
		{
			return true;
		}

		const FVector SafeDirection = Direction.GetSafeNormal2D();
		if (SafeDirection.IsNearlyZero())
		{
			return false;
		}

		const float HalfAngleRadians = FMath::DegreesToRadians(FMath::Clamp(FullAngleDegrees, 1.0f, 360.0f) * 0.5f);
		return FVector::DotProduct(SafeDirection, Offset.GetSafeNormal2D()) >= FMath::Cos(HalfAngleRadians);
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
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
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
	if (!World || !TargetSubsystem)
	{
		return;
	}

	const double CurrentTime = World->GetTimeSeconds();
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [TargetSubsystem, CurrentTime, DeltaTime](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterTargetFragment> Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const TArrayView<FASMassMonsterCombatFragment> Combats = Context.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const TArrayView<FASMassMonsterMeleeRuntimeFragment> MeleeRuntimes =
			Context.GetMutableFragmentView<FASMassMonsterMeleeRuntimeFragment>();
		const TConstArrayView<FASMassMonsterSummonRuntimeFragment> SummonRuntimes =
			Context.GetFragmentView<FASMassMonsterSummonRuntimeFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const TConstArrayView<FASMassMonsterRuntimeStatsFragment> RuntimeStats = Context.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterMeleeConfigFragment& MeleeConfig =
			Context.GetConstSharedFragment<FASMassMonsterMeleeConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			FASMassMonsterMeleeRuntimeFragment& MeleeRuntime = MeleeRuntimes[EntityIt];
			const bool bUseFallbackMelee = !SummonRuntimes.IsEmpty()
				&& SummonRuntimes[EntityIt].bUseFallbackMelee;
			if (!ASMassMonsterMelee::UsesMelee(Config, bUseFallbackMelee))
			{
				continue;
			}

			if (HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				Combat.AttackState = EASMassMonsterAttackState::Ready;
				MeleeRuntime.LockedTarget = FASTargetHandle();
				continue;
			}

			FTransform& EntityTransform = Transforms[EntityIt].GetMutableTransform();
			const FVector SourceLocation = EntityTransform.GetLocation();
			const float EffectiveAttackRange = ASMassMonsterMelee::GetAttackRange(
				Config, MeleeConfig, bUseFallbackMelee);

			switch (Combat.AttackState)
			{
			case EASMassMonsterAttackState::Ready:
			{
				if (CurrentTime < Combat.NextAttackTimeSeconds)
				{
					Combat.AttackState = EASMassMonsterAttackState::Recovering;
					break;
				}

				if (Behaviors[EntityIt].State != EASMassMonsterState::Attack
					|| !Targets[EntityIt].HasTarget())
				{
					break;
				}

				FASTargetSnapshot TargetSnapshot;
				if (!TargetSubsystem->ResolveTarget(Targets[EntityIt].GetActiveTarget(), TargetSnapshot)
					|| !TargetSnapshot.bAlive || !TargetSnapshot.bAttackable || !TargetSnapshot.Actor.IsValid()
					|| FVector::DistSquared2D(SourceLocation, TargetSnapshot.Location)
						> FMath::Square(EffectiveAttackRange))
				{
					break;
				}

				const FVector DesiredDirection = (TargetSnapshot.Location - SourceLocation).GetSafeNormal2D();
				const FVector CurrentDirection = EntityTransform.GetRotation().GetForwardVector().GetSafeNormal2D();
				MeleeRuntime.AttackOrigin = SourceLocation;
				MeleeRuntime.LockedTarget = TargetSnapshot.Handle;
				MeleeRuntime.LockedDirection = CurrentDirection.IsNearlyZero() ? DesiredDirection : CurrentDirection;
				Combat.PhaseEndTimeSeconds = CurrentTime + MeleeConfig.WindupDuration;
				Combat.AttackState = MeleeConfig.WindupDuration > 0.0f
					? EASMassMonsterAttackState::Windup
					: EASMassMonsterAttackState::Executing;
				break;
			}

			case EASMassMonsterAttackState::Windup:
			{
				// Nav 이동은 잠그지만 군집/Actor 분리 보정은 유지하므로 실제 공격 원점은 계속 따라간다.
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

				if (CurrentTime >= Combat.PhaseEndTimeSeconds)
				{
					Combat.AttackState = EASMassMonsterAttackState::Executing;
				}
				break;
			}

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
						MeleeConfig.HitAngleDegrees))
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

				Combat.NextAttackTimeSeconds = CurrentTime
					+ ASMassMonsterMelee::GetAttackCooldown(Config, MeleeConfig, bUseFallbackMelee);
				Combat.AttackState = EASMassMonsterAttackState::Recovering;
				MeleeRuntime.LockedTarget = FASTargetHandle();
				break;
			}

			case EASMassMonsterAttackState::Recovering:
				if (CurrentTime >= Combat.NextAttackTimeSeconds)
				{
					Combat.AttackState = EASMassMonsterAttackState::Ready;
				}
				break;
			}
		}
	});
}
