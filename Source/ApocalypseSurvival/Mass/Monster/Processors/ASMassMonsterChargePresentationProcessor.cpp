#include "Mass/Monster/Processors/ASMassMonsterChargePresentationProcessor.h"

#include "Engine/World.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterChargePresentationSubsystem.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterRangedAttackProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "MassReplicationFragments.h"
#include "MassRepresentationFragments.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterChargePresentationProcessor)

UASMassMonsterChargePresentationProcessor::UASMassMonsterChargePresentationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Client
		| EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterRangedAttackProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterVisualizationProcessor::StaticClass()->GetFName());
}

void UASMassMonsterChargePresentationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterRangedConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterChargePresentationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World || World->IsNetMode(NM_DedicatedServer))
	{
		return;
	}
	UASMassMonsterChargePresentationSubsystem* Charges = World->GetSubsystem<UASMassMonsterChargePresentationSubsystem>();
	if (!Charges)
	{
		return;
	}

	const double ServerTime = UASVisionFunctionLibrary::GetServerTimeSeconds(World);
	const bool bCanAwaitReplicatedProjectile = World->IsNetMode(NM_Client);
	EntityQuery.ForEachEntityChunk(Context, [Charges, ServerTime, bCanAwaitReplicatedProjectile](FMassExecutionContext& Chunk)
	{
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterRangedConfigFragment>();
		if (!Config.ProjectileVFX || Config.Windup <= 0.0f)
		{
			return;
		}
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Representations = Chunk.GetFragmentView<FMassRepresentationFragment>();
		const auto Fog = Chunk.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Combats = Chunk.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto HitReactions = Chunk.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto VisualStates = Chunk.GetFragmentView<FASMassMonsterVisualStateFragment>();
		const auto NetworkIds = Chunk.GetFragmentView<FMassNetworkIDFragment>();

		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			const auto& Representation = Representations[It];
			const bool bCasting = !VisualStates.IsEmpty() && VisualStates[It].State == EASMassMonsterVisualState::Casting;
			if (Representation.bIsPendingDestruction || Representation.CurrentRepresentation != EMassRepresentationType::StaticMeshInstance
				|| !Fog[It].bVisibleToLocalTeam || bCasting || Healths[It].CurrentHealth <= 0.0f
				|| HitReactions[It].IsControlActive(ServerTime))
			{
				continue;
			}
			const auto& Combat = Combats[It];
			const bool bWindingUp = Combat.AttackState == EASMassMonsterAttackState::Windup;
			const float Elapsed = static_cast<float>(FMath::Max(0.0, ServerTime - Combat.AttackStartTimeSeconds));
			const bool bShowCharge = bWindingUp && Elapsed < Config.Windup;
			const bool bAwaitProjectile = bWindingUp
				|| (bCanAwaitReplicatedProjectile && Combat.AttackState == EASMassMonsterAttackState::Recovering);
			if (bShowCharge || bAwaitProjectile)
			{
				const FMassNetworkID Shooter = NetworkIds.IsEmpty() ? FMassNetworkID() : NetworkIds[It].NetID;
				Charges->RefreshCharge(Chunk.GetEntity(It), Shooter, Combat.AttackSequence,
					static_cast<float>(Combat.AttackStartTimeSeconds), Elapsed, bShowCharge, Transforms[It].GetTransform(), Config);
			}
		}
	});
	Charges->FinishUpdate(ServerTime);
}
