#include "Mass/Monster/Processors/ASMassMonsterSkeletalPresentationProcessor.h"

#include "MassActorSubsystem.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "MassRepresentationFragments.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterSkeletalPresentationActor.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "Mass/Monster/Processors/ASMassMonsterVATProcessor.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterSkeletalPresentationProcessor)

UASMassMonsterSkeletalPresentationProcessor::UASMassMonsterSkeletalPresentationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Client
		| EProcessorExecutionFlags::Server
		| EProcessorExecutionFlags::Standalone);
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterVisualizationProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterVATProcessor::StaticClass()->GetFName());
}

void UASMassMonsterSkeletalPresentationProcessor::ConfigureQueries(
	const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterPresentationConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterRangedConfigFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterSkeletalPresentationProcessor::Execute(
	FMassEntityManager& EntityManager,
	FMassExecutionContext& Context)
{
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const double CurrentServerTime = UASVisionFunctionLibrary::GetServerTimeSeconds(GetWorld());
	EntityQuery.ForEachEntityChunk(Context, [DeltaTime, CurrentServerTime](FMassExecutionContext& QueryContext)
	{
		const TArrayView<FMassActorFragment> Actors =
			QueryContext.GetMutableFragmentView<FMassActorFragment>();
		const TConstArrayView<FTransformFragment> Transforms =
			QueryContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FMassRepresentationFragment> Representations =
			QueryContext.GetFragmentView<FMassRepresentationFragment>();
		const TConstArrayView<FASMassMonsterFogVisibilityFragment> FogVisibility =
			QueryContext.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		const TConstArrayView<FASMassMonsterHealthFragment> Healths =
			QueryContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors =
			QueryContext.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterCombatFragment> Combats =
			QueryContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions =
			QueryContext.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const TConstArrayView<FASMassMonsterVATPlaybackFragment> VATPlaybacks =
			QueryContext.GetFragmentView<FASMassMonsterVATPlaybackFragment>();
		const FASMassMonsterPresentationConfigFragment& Config =
			QueryContext.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
		const FASMassMonsterRangedConfigFragment* RangedConfig =
			QueryContext.GetConstSharedFragmentPtr<FASMassMonsterRangedConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			AASMassMonsterSkeletalPresentationActor* PresentationActor =
				Cast<AASMassMonsterSkeletalPresentationActor>(Actors[EntityIt].GetMutable());
			if (!PresentationActor)
			{
				continue;
			}

			const FTransform& EntityTransform = Transforms[EntityIt].GetTransform();
			// Mass Representation은 Actor를 대여하거나 LOD가 바뀌는 순간의 위치만 맞춘다.
			// 활성화된 Presentation Actor는 이 Processor가 매 프레임 Entity Transform을 따라가게 한다.
			PresentationActor->SetActorTransform(
				EntityTransform,
				false,
				nullptr,
				ETeleportType::TeleportPhysics);
			PresentationActor->ApplyConfiguration(Config);
			const FASMassMonsterVATPlaybackFragment* VATPlayback =
				VATPlaybacks.IsEmpty() ? nullptr : &VATPlaybacks[EntityIt];
			PresentationActor->UpdatePresentation(
				Config,
				Behaviors[EntityIt].State,
				Combats[EntityIt].AttackState,
				Combats[EntityIt].AttackSequence,
				Combats[EntityIt].AttackStartTimeSeconds,
				HitReactions[EntityIt].Reaction,
				HitReactions[EntityIt].ReactionSequence,
				Healths[EntityIt].CurrentHealth,
				Healths[EntityIt].CurrentHealth <= 0.0f,
				EntityTransform.GetLocation(),
				CurrentServerTime,
				DeltaTime,
				VATPlayback);
			PresentationActor->PreparePresentationPose();
			const FMassRepresentationFragment& Representation = Representations[EntityIt];
			const bool bActiveActor = Representation.CurrentRepresentation == EMassRepresentationType::HighResSpawnedActor
				&& !Representation.IsWaitingForActorVisualReadiness();
			// ISM 제출이 지연되는 복귀 프레임에는 Mass가 보유 중인 Actor를 계속 표시한다.
			const bool bWaitingForISM = Representation.CurrentRepresentation == EMassRepresentationType::StaticMeshInstance
				&& Representation.PrevRepresentation == EMassRepresentationType::HighResSpawnedActor
				&& VATPlayback && !VATPlayback->bSubmittedISMThisFrame;
			const bool bVisible = !Representation.bIsPendingDestruction
				&& FogVisibility[EntityIt].bVisibleToLocalTeam
				&& (bActiveActor || bWaitingForISM)
				&& PresentationActor->IsVisualReady();
			PresentationActor->SetPresentationVisible(bVisible);
			const FASMassMonsterCombatFragment& Combat = Combats[EntityIt];
			const float AttackElapsed = static_cast<float>(FMath::Max(0.0, CurrentServerTime - Combat.AttackStartTimeSeconds));
			PresentationActor->UpdateRangedCharge(RangedConfig, Combat.AttackSequence, AttackElapsed,
				bVisible && Healths[EntityIt].CurrentHealth > 0.0f
				&& Combat.AttackState == EASMassMonsterAttackState::Windup
				&& !HitReactions[EntityIt].IsControlActive(CurrentServerTime));
		}
	});
}
