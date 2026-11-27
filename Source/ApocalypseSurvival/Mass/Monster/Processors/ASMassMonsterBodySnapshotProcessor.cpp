#include "Mass/Monster/Processors/ASMassMonsterBodySnapshotProcessor.h"

#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Processors/ASMassMonsterClientInterpolationProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "MassNavigationProcessors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterBodySnapshotProcessor)

UASMassMonsterBodySnapshotProcessor::UASMassMonsterBodySnapshotProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::Movement);
	ExecutionOrder.ExecuteAfter.Add(UMassNavigationSmoothHeightProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterClientInterpolationProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterVisualizationProcessor::StaticClass()->GetFName());
}

void UASMassMonsterBodySnapshotProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FAgentHeightFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterClientInterpolationFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterBodySnapshotProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = Context.GetWorld();
	auto* Targets = World ? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
	if (!Targets)
	{
		return;
	}

	const bool bClient = World->GetNetMode() == NM_Client;
	TArray<UASMassMonsterTargetQuerySubsystem::FBodySnapshotEntry> Bodies;
	EntityQuery.ForEachEntityChunk(Context, [&Bodies, bClient](FMassExecutionContext& Chunk)
	{
		const auto Interpolations = Chunk.GetFragmentView<FASMassMonsterClientInterpolationFragment>();
		if (bClient && (!Chunk.DoesArchetypeHaveTag<FASMassMonsterClientReplicaTag>() || Interpolations.IsEmpty()))
		{
			return;
		}

		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Radii = Chunk.GetFragmentView<FAgentRadiusFragment>();
		const auto Heights = Chunk.GetFragmentView<FAgentHeightFragment>();
		const auto Velocities = Chunk.GetFragmentView<FMassVelocityFragment>();
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto FogStates = Chunk.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		Bodies.Reserve(Bodies.Num() + Chunk.GetNumEntities());
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			if (Healths[It].CurrentHealth <= 0.0f || (bClient && !Interpolations[It].bInitialized))
			{
				continue;
			}

			const bool bVisible = !FogStates.IsEmpty() && FogStates[It].bInitialized && FogStates[It].bVisibleToLocalTeam;
			auto& Entry = Bodies.Add_GetRef({{Transforms[It].GetTransform().GetLocation(), FMath::Max(1.0f, Radii[It].Radius),
				Heights[It].Height}, bVisible});
			if (bClient)
			{
				const auto& Interpolation = Interpolations[It];
				Entry.SteeringSeconds = FMath::Max(0.0f, Interpolation.DurationSeconds - Interpolation.ElapsedSeconds);
				if (Entry.SteeringSeconds > UE_SMALL_NUMBER)
				{
					Entry.SteeringVelocity = FVector3f((Interpolation.TargetLocation - Entry.Body.Base) / Entry.SteeringSeconds);
				}
			}
			else if (!Velocities.IsEmpty())
			{
				Entry.SteeringVelocity = FVector3f(Velocities[It].Value);
				Entry.SteeringSeconds = TNumericLimits<float>::Max();
			}
		}
	});
	Targets->SetBodySnapshot(MoveTemp(Bodies));
}
