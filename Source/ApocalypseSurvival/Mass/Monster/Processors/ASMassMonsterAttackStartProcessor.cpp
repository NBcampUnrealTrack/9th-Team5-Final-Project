#include "Mass/Monster/Processors/ASMassMonsterAttackStartProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Processors/ASMassMonsterMeleeAttackProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterRangedAttackProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonTypes.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#if !UE_BUILD_SHIPPING
#include "Mass/Monster/Testing/ASMassMonsterNavigationBenchmark.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterAttackStartProcessor)

CSV_DEFINE_CATEGORY(MassMonsterAttackTiming, true);

namespace
{
	constexpr int32 BaselineStartsPerFrame = 12;
	constexpr double MaxDeferralSeconds = 0.16;
}

UASMassMonsterAttackStartProcessor::UASMassMonsterAttackStartProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterMeleeAttackProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterRangedAttackProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterNavigationProcessor::StaticClass()->GetFName());
}

void UASMassMonsterAttackStartProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FASMassMonsterAttackTimingFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
}

void UASMassMonsterAttackStartProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterAttackStartProcessor);
	CSV_SCOPED_TIMING_STAT(MassMonsterAttackTiming, AttackStartScheduling);

	const UWorld* World = GetWorld();
	const auto* Targets = World ? World->GetSubsystem<UASMonsterTargetSubsystem>() : nullptr;
	if (!Targets)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	TArray<ASMassMonsterAttackTiming::FStartRequest> Eligible;
	EntityQuery.ForEachEntityChunk(Context, [Now, &Eligible](FMassExecutionContext& Chunk)
	{
		const auto Timings = Chunk.GetMutableFragmentView<FASMassMonsterAttackTimingFragment>();
		const auto Combats = Chunk.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto ActiveTargets = Chunk.GetFragmentView<FASMassMonsterTargetFragment>();
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto HitReactions = Chunk.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			FASMassMonsterAttackTimingFragment& Timing = Timings[It];
			if (!Timing.bRequested || Combats[It].AttackState != EASMassMonsterAttackState::Ready
				|| Healths[It].CurrentHealth <= 0.0f || Healths[It].bIncapacitated || HitReactions[It].IsControlActive(Now)
				|| Timing.Target != ActiveTargets[It].GetActiveTarget())
			{
				Timing.ClearRequest();
				continue;
			}

			Timing.bRequested = false;
			if (Now >= Timing.EligibleAt)
			{
				const bool bWindup = Timing.WindupSeconds > 0.0f
					|| Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile;
				Eligible.Add({Chunk.GetEntity(It), Timing.EligibleAt,
					bWindup ? EASMassMonsterAttackState::Windup : EASMassMonsterAttackState::Executing});
			}
		}
	});

	const int32 StartCount = ASMassMonsterAttackTiming::GetStartCount(Eligible, Now, Context.GetDeltaTimeSeconds(),
		BaselineStartsPerFrame, MaxDeferralSeconds);
#if !UE_BUILD_SHIPPING
	FASMassMonsterNavigationBenchmark* Benchmark = StartCount > 0 ? FASMassMonsterNavigationBenchmark::Find(World) : nullptr;
#endif
	int32 Started = 0;
	for (int32 Index = 0; Index < StartCount; ++Index)
	{
		const ASMassMonsterAttackTiming::FStartRequest& Request = Eligible[Index];
		auto& Timing = EntityManager.GetFragmentDataChecked<FASMassMonsterAttackTimingFragment>(Request.Entity);
		auto& Combat = EntityManager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Request.Entity);
		FASTargetSnapshot Target;
		if (Targets->ResolveTarget(Timing.Target, Target) && Target.bAlive && Target.bAttackable)
		{
			Combat.BeginAttack(Request.StartState, Now, Now + Timing.WindupSeconds);
			EntityManager.GetFragmentDataChecked<FASMassMonsterTargetFragment>(Request.Entity)
				.MarkBlockingAttackStarted(Timing.Target);
#if !UE_BUILD_SHIPPING
			if (Benchmark)
			{
				Benchmark->RecordBarricadeAttackStart(EntityManager, Request.Entity, Target, Combat.AttackStartTimeSeconds);
			}
#endif
			++Started;
		}
		Timing.ClearRequest();
	}

	CSV_CUSTOM_STAT(MassMonsterAttackTiming, EligibleAttackStarts, Eligible.Num(), ECsvCustomStatOp::Accumulate);
	CSV_CUSTOM_STAT(MassMonsterAttackTiming, StartedAttacks, Started, ECsvCustomStatOp::Accumulate);
}
