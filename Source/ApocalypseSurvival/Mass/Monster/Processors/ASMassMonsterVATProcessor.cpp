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

namespace
{
	struct FASMassMonsterVATCustomData
	{
		float Frame = 0.0f;
		float EnrageAmount = 0.0f;
		float PreviousFrame = 0.0f;
		float PreviousWeight = 0.0f;
	};

	float GetClipDuration(const FAnimToTextureAnimInfo& Frames, const float SampleRate)
	{
		return (Frames.EndFrame - Frames.StartFrame) / SampleRate;
	}

	void ApplyVisualState(const FASMassMonsterVisualStateFragment& Visual,
		const FASMassMonsterPresentationConfigFragment& Config, const UAnimToTextureDataAsset& VAT,
		const double ServerTime, EASMassMonsterVATClip& Clip, TOptional<float>& ExplicitTime)
	{
		const float Elapsed = static_cast<float>(FMath::Max(0.0, ServerTime - Visual.StartTimeSeconds));
		const int32 DeathIndex = Config.GetVATAnimationIndex(EASMassMonsterVATClip::Death);
		const FAnimToTextureAnimInfo& DeathFrames = VAT.Animations[DeathIndex];
		const float DeathDuration = GetClipDuration(DeathFrames, VAT.SampleRate);
		switch (Visual.State)
		{
		case EASMassMonsterVisualState::Downed:
			if (Elapsed < DeathDuration || !Config.DownedLoopAnimation)
			{
				Clip = EASMassMonsterVATClip::Death;
				ExplicitTime = FMath::Min(Elapsed, DeathDuration);
			}
			else
			{
				Clip = EASMassMonsterVATClip::DownedLoop;
				ExplicitTime = Elapsed - DeathDuration;
			}
			break;
		case EASMassMonsterVisualState::GettingUp:
			Clip = Config.GetUpAnimation ? EASMassMonsterVATClip::GetUp : EASMassMonsterVATClip::Death;
			ExplicitTime = Elapsed * Visual.PlayRate;
			if (!Config.GetUpAnimation)
			{
				ExplicitTime = DeathDuration - ExplicitTime.GetValue();
			}
			break;
		case EASMassMonsterVisualState::Casting:
			Clip = Config.CastAnimation ? EASMassMonsterVATClip::Cast : EASMassMonsterVATClip::Attack;
			ExplicitTime = Elapsed * Visual.PlayRate;
			break;
		case EASMassMonsterVisualState::Enraged:
			if (Clip == EASMassMonsterVATClip::Walk && Config.RunAnimation)
			{
				Clip = EASMassMonsterVATClip::Run;
			}
			break;
		case EASMassMonsterVisualState::Automatic:
			break;
		}
	}

	void UpdateBlend(FASMassMonsterVATPlaybackFragment& Playback,
		const FASMassMonsterPresentationConfigFragment& Config, EASMassMonsterVATClip Clip,
		const FASMassMonsterVisualStateFragment* ExplicitVisual, bool bHadPreviousFrame, float DeltaTime)
	{
		const EASMassMonsterVisualState State = ExplicitVisual ? ExplicitVisual->State : EASMassMonsterVisualState::Automatic;
		const double StartTime = ExplicitVisual ? ExplicitVisual->StartTimeSeconds : 0.0;
		const bool bEnteringExplicitState = ExplicitVisual
			&& (State != Playback.ExplicitVisualState || StartTime != Playback.ExplicitVisualStartTimeSeconds);
		Playback.ExplicitVisualState = State;
		Playback.ExplicitVisualStartTimeSeconds = StartTime;

		if (bHadPreviousFrame && (Playback.Clip != Clip || bEnteringExplicitState))
		{
			Playback.PreviousClip = Playback.Clip;
			Playback.PreviousPlaybackTime = Playback.PlaybackTime;
			Playback.PreviousFrame = Playback.Frame;
			Playback.ActiveBlendDuration = FMath::Max(0.0f, Config.BlendDuration);
			Playback.BlendTimeRemaining = Playback.ActiveBlendDuration;
		}
		else
		{
			Playback.BlendTimeRemaining = FMath::Max(0.0f, Playback.BlendTimeRemaining - DeltaTime);
		}
		Playback.PreviousWeight = Playback.ActiveBlendDuration > UE_SMALL_NUMBER
			? Playback.BlendTimeRemaining / Playback.ActiveBlendDuration : 0.0f;
	}
}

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
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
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
	TMap<FMassLODSignificanceRange*, bool> Batches;

	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& ChunkContext)
	{
		const FASMassMonsterPresentationConfigFragment& Config =
			ChunkContext.GetConstSharedFragment<FASMassMonsterPresentationConfigFragment>();
		const FASMassMonsterConfigFragment& MonsterConfig = ChunkContext.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterMeleeConfigFragment* MeleeConfig = ASMassMonsterUsesPrimaryMelee(MonsterConfig.AttackPattern)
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
		const auto VisualStates = ChunkContext.GetFragmentView<FASMassMonsterVisualStateFragment>();
		const auto Healths = ChunkContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Reactions = ChunkContext.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Representations = ChunkContext.GetMutableFragmentView<FMassRepresentationFragment>();
		const auto LODs = ChunkContext.GetFragmentView<FMassRepresentationLODFragment>();
		const auto Playbacks = ChunkContext.GetMutableFragmentView<FASMassMonsterVATPlaybackFragment>();

		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FASMassMonsterVATPlaybackFragment& Playback = Playbacks[It];
			Playback.bSubmittedISMThisFrame = false;
			Playback.EnrageAmount = 0.0f;
			const bool bHadPreviousFrame = Playback.bHasPreviousLocation;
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
			const bool bDead = Healths[It].CurrentHealth <= 0.0f;
			if (bDead)
			{
				Clip = EASMassMonsterVATClip::Death;
			}
			else if (bAttackPlaying)
			{
				Clip = EASMassMonsterVATClip::Attack;
			}

			TOptional<float> ExplicitTime;
			const FASMassMonsterVisualStateFragment* ExplicitVisual = nullptr;
			if (!VisualStates.IsEmpty())
			{
				const FASMassMonsterVisualStateFragment& Visual = VisualStates[It];
				Playback.EnrageAmount = Visual.State == EASMassMonsterVisualState::Enraged ? 1.0f : 0.0f;
				if (!bDead && Visual.State != EASMassMonsterVisualState::Automatic)
				{
					ApplyVisualState(Visual, Config, VAT, ServerTime, Clip, ExplicitTime);
					ExplicitVisual = ExplicitTime.IsSet() ? &Visual : nullptr;
				}
			}
			const FAnimToTextureAnimInfo& Frames = VAT.Animations[Config.GetVATAnimationIndex(Clip)];
			const float Duration = GetClipDuration(Frames, VAT.SampleRate);
			const bool bLoop = Clip == EASMassMonsterVATClip::Idle || Clip == EASMassMonsterVATClip::Walk
				|| Clip == EASMassMonsterVATClip::Run || Clip == EASMassMonsterVATClip::DownedLoop;
			const float AnimationAdvance = Clip == EASMassMonsterVATClip::Walk ? WalkAdvance : DeltaTime;
			const float Elapsed = ExplicitTime.IsSet() ? ExplicitTime.GetValue()
				: Clip == EASMassMonsterVATClip::Attack
					? AttackTime * AttackDuration / FMath::Max(UE_SMALL_NUMBER, AttackPlaybackWindow)
					: (Playback.Clip == Clip ? Playback.PlaybackTime + AnimationAdvance : 0.0f);
			UpdateBlend(Playback, Config, Clip, ExplicitVisual, bHadPreviousFrame, DeltaTime);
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
					Batches.Add(Batch, Config.bUseExtendedVATCustomData);
				}
			}
		}
	});

	// 각 ISM 배치의 Transform 요청 순서에 맞춰 동일한 Entity의 프레임을 기록한다.
	TSet<FISMCSharedDataKey> WrittenComponents;
	for (const auto& [Batch, bUseExtendedCustomData] : Batches)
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
			if (bUseExtendedCustomData)
			{
				const FASMassMonsterVATCustomData CustomData = Playback
					? FASMassMonsterVATCustomData{Playback->Frame, Playback->EnrageAmount,
						Playback->PreviousFrame, Playback->PreviousWeight}
					: FASMassMonsterVATCustomData{};
				Batch->AddBatchedCustomData(CustomData, {});
			}
			else
			{
				Batch->AddBatchedCustomData(Playback ? Playback->Frame : 0.0f, {});
			}
			if (Playback)
			{
				Playback->bSubmittedISMThisFrame = true;
			}
		}
	}
}
