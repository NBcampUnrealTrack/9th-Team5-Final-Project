#include "Mass/Monster/Processors/ASMassMonsterBodySnapshotProcessor.h"

#include "Engine/World.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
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
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterClientInterpolationFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterProneTraversalConfigFragment>(EMassFragmentPresence::Optional);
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
	const double Now = UASVisionFunctionLibrary::GetServerTimeSeconds(World);
	TArray<UASMassMonsterTargetQuerySubsystem::FBodySnapshotEntry> Bodies;
	TArray<UASMassMonsterTargetQuerySubsystem::FProneBody> ProneBodies;
	EntityQuery.ForEachEntityChunk(Context, [&Bodies, &ProneBodies, bClient, Now](FMassExecutionContext& Chunk)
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
		const auto VisualStates = Chunk.GetFragmentView<FASMassMonsterVisualStateFragment>();
		const auto FogStates = Chunk.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		const auto* Profile = Chunk.GetConstSharedFragmentPtr<FASMassMonsterProneTraversalConfigFragment>();
		Bodies.Reserve(Bodies.Num() + Chunk.GetNumEntities());
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			if (Healths[It].CurrentHealth <= 0.0f || (bClient && !Interpolations[It].bInitialized))
			{
				continue;
			}

			const FTransform& Transform = Transforms[It].GetTransform();
			const ASMassMonsterBodyCollision::FBody Body{Transform.GetLocation(), FMath::Max(1.0f, Radii[It].Radius), Heights[It].Height};
			const auto* Visual = VisualStates.IsEmpty() ? nullptr : &VisualStates[It];
			if (ASMassMonsterProneTraversal::IsProne(Visual, Profile, Now))
			{
				const bool bHasFootprint = Profile && Profile->FootprintMax.X > Profile->FootprintMin.X
					&& Profile->FootprintMax.Y > Profile->FootprintMin.Y;
				const FVector2D Radius(Body.Radius, Body.Radius);
				ProneBodies.Add({Body.Base, Transform.GetRotation(), bHasFootprint ? Profile->FootprintMin : -Radius,
					bHasFootprint ? Profile->FootprintMax : Radius,
					Profile && Profile->ClearanceHeight > 0.0f ? Profile->ClearanceHeight : Body.Radius, Chunk.GetEntity(It),
					Visual->StartTimeSeconds});
				continue;
			}

			const bool bVisible = !FogStates.IsEmpty() && FogStates[It].bInitialized && FogStates[It].bVisibleToLocalTeam;
			const FMassEntityHandle Entity = Chunk.GetEntity(It);
			if (Visual && Visual->State == EASMassMonsterVisualState::GettingUp)
			{
				ASMassMonsterProneTraversal::ForEachStandingReservation(Body, Transform, Profile,
					[&Bodies, bVisible, Entity](const ASMassMonsterBodyCollision::FBody& Reserved)
					{
						Bodies.Add({Reserved, bVisible, FVector3f::ZeroVector, 0.0f, Entity});
					});
				continue;
			}

			auto& Entry = Bodies.Add_GetRef({Body, bVisible, FVector3f::ZeroVector, 0.0f, Entity});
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
	Targets->SetBodySnapshot(MoveTemp(Bodies), MoveTemp(ProneBodies));
}
