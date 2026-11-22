#include "Mass/Monster/Processors/ASMassMonsterEngagementProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterMeleeAttackProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterEngagementSubsystem.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterEngagementProcessor)

UASMassMonsterEngagementProcessor::UASMassMonsterEngagementProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterMeleeAttackProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterNavigationProcessor::StaticClass()->GetFName());
}

void UASMassMonsterEngagementProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentHeightFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterEngagementProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterEngagementProcessor);
	UWorld* World = GetWorld();
	auto* Engagement = World ? World->GetSubsystem<UASMassMonsterEngagementSubsystem>() : nullptr;
	const auto* TargetSubsystem = World ? World->GetSubsystem<UASMonsterTargetSubsystem>() : nullptr;
	if (!Engagement || !TargetSubsystem)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	TArray<FASMassMonsterEngagementAgent> Agents;
	EntityQuery.ForEachEntityChunk(Context, [&Agents, Now](FMassExecutionContext& Context)
	{
		const auto Transforms = Context.GetFragmentView<FTransformFragment>();
		const auto Radii = Context.GetFragmentView<FAgentRadiusFragment>();
		const auto Heights = Context.GetFragmentView<FAgentHeightFragment>();
		const auto Healths = Context.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Reactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Combats = Context.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const auto Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const auto& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const bool bUsesSlots = ASMassMonsterUsesPrimaryMelee(Config.AttackPattern);

		for (FMassExecutionContext::FEntityIterator It = Context.CreateEntityIterator(); It; ++It)
		{
			if (Healths[It].CurrentHealth <= 0.0f)
			{
				continue;
			}
			FASMassMonsterEngagementAgent& Agent = Agents.AddDefaulted_GetRef();
			Agent.Entity = Context.GetEntity(It);
			Agent.Location = Transforms[It].GetTransform().GetLocation();
			Agent.Radius = FMath::Max(1.0f, Radii[It].Radius);
			Agent.Height = FMath::Max(1.0f, Heights[It].Height);
			if (bUsesSlots && (Behaviors[It].State == EASMassMonsterState::Chase
				|| Behaviors[It].State == EASMassMonsterState::Attack))
			{
				Agent.Target = Targets[It].GetActiveTarget();
				Agent.AttackReach = Config.AttackRange + Config.HitRadius;
				Agent.bControlled = Reactions[It].IsControlActive(Now);
				Agent.bAttackMovementLocked = ASMassMonsterMelee::IsMovementLocked(Combats[It], Now);
			}
		}
	});

	Engagement->Update(*TargetSubsystem, Agents, Now);
	EntityQuery.ForEachEntityChunk(Context, [Engagement](FMassExecutionContext& Context)
	{
		const auto& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		if (!ASMassMonsterUsesPrimaryMelee(Config.AttackPattern))
		{
			return;
		}
		const auto Targets = Context.GetFragmentView<FASMassMonsterTargetFragment>();
		const auto Behaviors = Context.GetMutableFragmentView<FASMassMonsterBehaviorFragment>();
		for (FMassExecutionContext::FEntityIterator It = Context.CreateEntityIterator(); It; ++It)
		{
			if (Behaviors[It].State != EASMassMonsterState::Chase && Behaviors[It].State != EASMassMonsterState::Attack)
			{
				continue;
			}
			const auto* Goal = Engagement->FindGoal(Context.GetEntity(It), Targets[It].GetActiveTarget());
			Behaviors[It].State = Goal && Goal->bAtSlot ? EASMassMonsterState::Attack : EASMassMonsterState::Chase;
		}
	});
}
