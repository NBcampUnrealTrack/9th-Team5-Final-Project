#include "Mass/Monster/Processors/ASMassMonsterVATProcessor.h"

#include "Animation/AnimSequence.h"
#include "AnimToTextureDataAsset.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "MassUpdateISMProcessor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterVATProcessor)

UASMassMonsterVATProcessor::UASMassMonsterVATProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllNetModes);
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterVisualizationProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UMassUpdateISMProcessor::StaticClass()->GetFName());
}

void UASMassMonsterVATProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FASMassMonsterVATPlaybackFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterPresentationConfigFragment>();
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>();
	EntityQuery.AddConstSharedRequirement<FASMassMonsterMeleeConfigFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterRangedConfigFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddSubsystemRequirement<UMassRepresentationSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UASMassMonsterVATProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	UMassRepresentationSubsystem* RepresentationSubsystem = World ? World->GetSubsystem<UMassRepresentationSubsystem>() : nullptr;
	if (!RepresentationSubsystem || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const double ServerTime = UASVisionFunctionLibrary::GetServerTimeSeconds(World);
	FMassInstancedStaticMeshInfoArrayView MeshInfos = RepresentationSubsystem->GetMutableInstancedStaticMeshInfos();
	TSet<FMassLODSignificanceRange*> Batches;

	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& ChunkContext)
	{
		const FASMassMonsterPresentationConfigFragment& Config =
			ChunkContext.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
		const FASMassMonsterConfigFragment& MonsterConfig = ChunkContext.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterMeleeConfigFragment* MeleeConfig = MonsterConfig.AttackPattern == EASMassMonsterAttackPattern::Melee
			? ChunkContext.GetConstSharedFragmentPtr<FASMassMonsterMeleeConfigFragment>() : nullptr;
		const FASMassMonsterRangedConfigFragment* RangedConfig =
			ChunkContext.GetConstSharedFragmentPtr<FASMassMonsterRangedConfigFragment>();
		const UAnimToTextureDataAsset& VAT = *Config.VertexAnimation;
		const float AttackDuration = Config.AttackAnimation ? Config.AttackAnimation->GetPlayLength() : 0.0f;
		const float RangedPlaybackWindow = RangedConfig ? RangedConfig->Windup + RangedConfig->Recovery : 0.0f;
		const bool bTimedRangedAttack = RangedPlaybackWindow > UE_SMALL_NUMBER;
		const float AttackPlaybackWindow = bTimedRangedAttack ? RangedPlaybackWindow : MeleeConfig
			? MeleeConfig->WindupDuration + MeleeConfig->RecoveryDuration : AttackDuration;
		const float WalkReferenceSpeed = FMath::Max(1.0f, MonsterConfig.MoveSpeed);
		const float MovementThresholdSq = FMath::Square(Config.WalkSpeedThreshold * DeltaTime);
		const auto Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const auto Behaviors = ChunkContext.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const auto Combats = ChunkContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto Healths = ChunkContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Reactions = ChunkContext.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Representations = ChunkContext.GetMutableFragmentView<FMassRepresentationFragment>();
		const auto LODs = ChunkContext.GetFragmentView<FMassRepresentationLODFragment>();
		const auto Playbacks = ChunkContext.GetMutableFragmentView<FASMassMonsterVATPlaybackFragment>();

		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FASMassMonsterVATPlaybackFragment& Playback = Playbacks[It];
			Playback.bSubmittedISMThisFrame = false;
			const FTransform& Transform = Transforms[It].GetTransform();
			const FVector Location = Transform.GetLocation();
			const double MovementDistanceSquared = FVector::DistSquared2D(Playback.PreviousLocation, Location);
			const bool bMoving = Playback.bHasPreviousLocation
				? DeltaTime > UE_SMALL_NUMBER && MovementDistanceSquared > MovementThresholdSq
				: Behaviors[It].State == EASMassMonsterState::Chase || Behaviors[It].State == EASMassMonsterState::ReturnHome;
			const float WalkAdvance = Playback.bHasPreviousLocation
				? FMath::Min(static_cast<float>(FMath::Sqrt(MovementDistanceSquared)) / WalkReferenceSpeed, 2.0f * DeltaTime)
				: DeltaTime;
			Playback.PreviousLocation = Location;
			Playback.bHasPreviousLocation = true;

			const FASMassMonsterCombatFragment& Combat = Combats[It];
			const FASMassMonsterHitReactionFragment& Reaction = Reactions[It];
			if (Playback.AttackSequence != Combat.AttackSequence)
			{
				Playback.AttackSequence = Combat.AttackSequence;
				Playback.bAttackInterrupted = false;
			}
			if (Playback.ReactionSequence != Reaction.ReactionSequence)
			{
				Playback.ReactionSequence = Reaction.ReactionSequence;
				Playback.bAttackInterrupted |= Reaction.Reaction != EASResolvedHitReaction::None
					&& Reaction.Reaction != EASResolvedHitReaction::VisualOnly;
			}
			const bool bAttackActive = Combat.AttackState == EASMassMonsterAttackState::Windup
				|| Combat.AttackState == EASMassMonsterAttackState::Executing;
			const float AttackTime = static_cast<float>(FMath::Max(0.0, ServerTime - Combat.AttackStartTimeSeconds));
			const bool bAttackInProgress = bTimedRangedAttack
				? Combat.AttackState == EASMassMonsterAttackState::Windup
					|| (Combat.AttackState == EASMassMonsterAttackState::Recovering && AttackTime < AttackPlaybackWindow)
				: AttackTime < AttackPlaybackWindow || (MeleeConfig && bAttackActive);
			const bool bAttackPlaying = AttackDuration > UE_SMALL_NUMBER && (Combat.AttackStartTimeSeconds > 0.0 || bAttackActive)
				&& bAttackInProgress && !Playback.bAttackInterrupted
				&& !Reaction.IsControlActive(ServerTime);
			EASMassMonsterVATClip Clip = bMoving ? EASMassMonsterVATClip::Walk : EASMassMonsterVATClip::Idle;
			if (Healths[It].CurrentHealth <= 0.0f)
			{
				Clip = EASMassMonsterVATClip::Death;
			}
			else if (bAttackPlaying)
			{
				Clip = EASMassMonsterVATClip::Attack;
			}

			const FAnimToTextureAnimInfo& Frames = VAT.Animations[static_cast<int32>(Clip)];
			const float Duration = (Frames.EndFrame - Frames.StartFrame) / VAT.SampleRate;
			const bool bLoop = Clip == EASMassMonsterVATClip::Idle || Clip == EASMassMonsterVATClip::Walk;
			const float AnimationAdvance = Clip == EASMassMonsterVATClip::Walk ? WalkAdvance : DeltaTime;
			const float Elapsed = Clip == EASMassMonsterVATClip::Attack
				? AttackTime * AttackDuration / FMath::Max(UE_SMALL_NUMBER, AttackPlaybackWindow)
				: (Playback.Clip == Clip ? Playback.PlaybackTime + AnimationAdvance : 0.0f);
			Playback.Clip = Clip;
			Playback.PlaybackTime = bLoop && Duration > UE_SMALL_NUMBER
				? FMath::Fmod(Elapsed, Duration)
				: FMath::Clamp(Elapsed, 0.0f, Duration);
			Playback.Frame = FMath::Min(Frames.StartFrame + Playback.PlaybackTime * VAT.SampleRate,
				static_cast<float>(Frames.EndFrame));

			FMassRepresentationFragment& Representation = Representations[It];
			const bool bPendingPromotion = !Representation.bIsPendingDestruction
				&& Representation.CurrentRepresentation == EMassRepresentationType::HighResSpawnedActor
				&& Representation.PrevRepresentation == EMassRepresentationType::StaticMeshInstance
				&& Representation.IsWaitingForActorVisualReadiness();
			const int32 MeshIndex = Representation.StaticMeshDescHandle.ToIndex();
			if ((bPendingPromotion || Representation.CurrentRepresentation == EMassRepresentationType::StaticMeshInstance)
				&& MeshInfos.IsValidIndex(MeshIndex))
			{
				FMassInstancedStaticMeshInfo& MeshInfo = MeshInfos[MeshIndex];
				const float Significance = bPendingPromotion ? Representation.PrevLODSignificance : LODs[It].LODSignificance;
				if (FMassLODSignificanceRange* Batch = MeshInfo.GetLODSignificanceRange(Significance))
				{
					if (bPendingPromotion)
					{
						// Movable ISM은 매 프레임 갱신 목록에 있어야 유지된다. 기본 ISM 갱신은
						// CurrentRepresentation이 Actor인 준비 구간을 건너뛴다.
						UMassUpdateISMProcessor::UpdateISMTransform(ChunkContext.GetEntity(It),
							MeshInfo, Transform, Representation.PrevTransform, Significance);
						Representation.PrevTransform = Transform;
					}
					Batches.Add(Batch);
				}
			}
		}
	});

	// 각 ISM 배치의 Transform 요청 순서에 맞춰 동일한 Entity의 프레임을 기록한다.
	TSet<FISMCSharedDataKey> WrittenComponents;
	for (FMassLODSignificanceRange* Batch : Batches)
	{
		// VAT Descriptor는 단일 Mesh를 쓰므로 이 범위의 CustomData는 한 컴포넌트에만 추가된다.
		if (!ensure(Batch->StaticMeshRefs.Num() == 1))
		{
			continue;
		}
		const FISMCSharedDataKey Key = Batch->StaticMeshRefs[0];
		if (WrittenComponents.Contains(Key))
		{
			continue;
		}
		WrittenComponents.Add(Key);
		const FMassISMCSharedData* Data = Batch->ISMCSharedDataPtr->GetDataForKey(Key);
		if (!Data)
		{
			continue;
		}
		for (const FMassEntityHandle Entity : Data->GetUpdateInstanceIds())
		{
			FASMassMonsterVATPlaybackFragment* Playback = EntityManager.IsEntityValid(Entity)
				? EntityManager.GetFragmentDataPtr<FASMassMonsterVATPlaybackFragment>(Entity)
				: nullptr;
			Batch->AddBatchedCustomData(Playback ? Playback->Frame : 0.0f, {});
			if (Playback)
			{
				Playback->bSubmittedISMThisFrame = true;
			}
		}
	}
}
