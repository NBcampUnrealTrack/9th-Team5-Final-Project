#include "Mass/Monster/Crowd/ASMassCrowdDensityProcessor.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterNavigationProcessor.h"
#include "Mass/Monster/Testing/ASMassMonsterNavigationBenchmark.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassCrowdDensityProcessor)

CSV_DEFINE_STAT_GLOBAL(ASMassCrowdDensity);

UASMassCrowdDensityProcessor::UASMassCrowdDensityProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterNavigationProcessor::StaticClass()->GetFName());
}

void UASMassCrowdDensityProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
}

void UASMassCrowdDensityProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassCrowdDensity);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassCrowdDensity);

	UWorld* World = GetWorld();
	UASMassCrowdFieldSubsystem* Subsystem = World ? World->GetSubsystem<UASMassCrowdFieldSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	TArray<FASCrowdAgentSample> Agents;
	FASCrowdFrameStats Stats;
	EntityQuery.ForEachEntityChunk(Context, [&Agents, &Stats](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Radii = Chunk.GetFragmentView<FAgentRadiusFragment>();
		const auto Health = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Behaviors = Chunk.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const auto Targets = Chunk.GetFragmentView<FASMassMonsterTargetFragment>();
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const bool bMelee = Config.AttackPattern == EASMassMonsterAttackPattern::Melee;

		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			if (Health[It].CurrentHealth <= 0.0f || Behaviors[It].State == EASMassMonsterState::Dead)
			{
				continue;
			}

			FASCrowdAgentSample& Agent = Agents.AddDefaulted_GetRef();
			Agent.Position = FVector2D(Transforms[It].GetTransform().GetLocation());
			Agent.Radius = Radii[It].Radius;
			const FASMassMonsterTargetFragment& Target = Targets[It];
			if (Behaviors[It].State == EASMassMonsterState::Chase)
			{
				++Stats.ChasingAgents;
				if (bMelee)
				{
					Agent.ChaseTarget = Target.GetActiveTarget();
				}
			}
		}
	});

	Stats.NonFlowAgents = Agents.Num();
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		const ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
		const UCapsuleComponent* Capsule = Character ? Character->GetCapsuleComponent() : nullptr;
		if (Capsule)
		{
			FASCrowdAgentSample& Agent = Agents.AddDefaulted_GetRef();
			Agent.Position = FVector2D(Capsule->GetComponentLocation());
			Agent.Radius = Capsule->GetScaledCapsuleRadius();
		}
	}

	const float DeltaTime = Context.GetDeltaTimeSeconds();
	Subsystem->Update(Agents, DeltaTime, Stats);
	if (FASMassMonsterNavigationBenchmark* Benchmark = FASMassMonsterNavigationBenchmark::Find(World))
	{
		Benchmark->RecordCrowdFrame(Stats, DeltaTime);
	}
}
