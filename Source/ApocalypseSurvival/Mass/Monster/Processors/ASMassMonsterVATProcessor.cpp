#include "Mass/Monster/Processors/ASMassMonsterVATProcessor.h"

#include "Animation/AnimSequence.h"
#include "AnimToTextureDataAsset.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASVisionFunctionLibrary.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "Math/RandomStream.h"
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
		float HitFlashAmount = 0.0f;
		FASMassMonsterVATPoseSample PreviousRenderPose;
	};
	static_assert(sizeof(FASMassMonsterVATCustomData) == 8 * sizeof(float));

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

	float GetBlendDuration(const FASMassMonsterPresentationConfigFragment& Config, EASMassMonsterVATClip Clip)
	{
		switch (Clip)
		{
		case EASMassMonsterVATClip::Attack: return Config.AttackBlendDuration;
		case EASMassMonsterVATClip::Death: return Config.DeathBlendDuration;
		default: return Config.BlendDuration;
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
			Playback.ActiveBlendDuration = FMath::Max(0.0f, GetBlendDuration(Config, Clip));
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
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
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
		const float WalkStartDistance = Config.WalkSpeedThreshold * DeltaTime;
		const float WalkStartDistanceSquared = FMath::Square(WalkStartDistance);
		const float WalkStopSpeedRatio = FMath::Clamp(Config.WalkStopSpeedRatio, 0.0f, 1.0f);
		const float WalkStopDistanceSquared = FMath::Square(WalkStartDistance * WalkStopSpeedRatio);
		const float WalkToIdleDelay = FMath::Max(0.0f, Config.WalkToIdleDelay);
		const float IdlePlayRateVariance = FMath::Clamp(Config.IdlePlayRateVariance, 0.0f, 1.0f);
		const auto Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
		const auto Behaviors = ChunkContext.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const auto Combats = ChunkContext.GetFragmentView<FASMassMonsterCombatFragment>();
		const auto VisualStates = ChunkContext.GetFragmentView<FASMassMonsterVisualStateFragment>();
		const auto Healths = ChunkContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Reactions = ChunkContext.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Representations = ChunkContext.GetFragmentView<FMassRepresentationFragment>();
		const auto LODs = ChunkContext.GetFragmentView<FMassRepresentationLODFragment>();
		const auto Playbacks = ChunkContext.GetMutableFragmentView<FASMassMonsterVATPlaybackFragment>();

		for (FMassExecutionContext::FEntityIterator It = ChunkContext.CreateEntityIterator(); It; ++It)
		{
			FASMassMonsterVATPlaybackFragment& Playback = Playbacks[It];
			Playback.EnrageAmount = 0.0f;
			const bool bHadPreviousFrame = Playback.bHasPreviousLocation;
			if (!bHadPreviousFrame)
			{
				const FMassEntityHandle Entity = ChunkContext.GetEntity(It);
				FRandomStream IdleRandom(static_cast<int32>(GetTypeHash(Entity)));
				Playback.IdleStartFraction = IdleRandom.GetFraction();
				Playback.IdlePlayRate = 1.0f + IdleRandom.FRandRange(-IdlePlayRateVariance, IdlePlayRateVariance);
			}
			const FTransform& Transform = Transforms[It].GetTransform();
			const FVector Location = Transform.GetLocation();
			const double MovementDistanceSquared = FVector::DistSquared2D(Playback.PreviousLocation, Location);
			const bool bWasWalking = Playback.Clip == EASMassMonsterVATClip::Walk;
			const float MovementThresholdSquared = bWasWalking ? WalkStopDistanceSquared : WalkStartDistanceSquared;
			const bool bMoving = bHadPreviousFrame
				? DeltaTime > UE_SMALL_NUMBER && MovementDistanceSquared > MovementThresholdSquared
				: Behaviors[It].State == EASMassMonsterState::Chase || Behaviors[It].State == EASMassMonsterState::ReturnHome;
			const float WalkAdvance = bHadPreviousFrame
				? FMath::Min(static_cast<float>(FMath::Sqrt(MovementDistanceSquared)) / WalkReferenceSpeed, 2.0f * DeltaTime)
				: DeltaTime;
			Playback.PreviousLocation = Location;
			Playback.bHasPreviousLocation = true;

			const FASMassMonsterCombatFragment& Combat = Combats[It];
			const FASMassMonsterHitReactionFragment& Reaction = Reactions[It];
			const bool bAttackStarted = Playback.AttackSequence != Combat.AttackSequence;
			const bool bReactionChanged = Playback.ReactionSequence != Reaction.ReactionSequence;
			const bool bDamageReceived = bHadPreviousFrame && Playback.DamageSequence != Reaction.DamageSequence;
			if (bAttackStarted)
			{
				Playback.AttackSequence = Combat.AttackSequence;
				Playback.bAttackInterrupted = false;
			}
			if (bReactionChanged)
			{
				Playback.ReactionSequence = Reaction.ReactionSequence;
				Playback.bAttackInterrupted |= Reaction.Reaction != EASResolvedHitReaction::None
					&& Reaction.Reaction != EASResolvedHitReaction::VisualOnly;
			}
			if (bDamageReceived)
			{
				Playback.HitFlashTimeRemaining = FMath::Max(0.0f, Config.HitFlashDuration);
			}
			else
			{
				Playback.HitFlashTimeRemaining = FMath::Max(0.0f, Playback.HitFlashTimeRemaining - DeltaTime);
			}
			Playback.DamageSequence = Reaction.DamageSequence;
			Playback.HitFlashAmount = Config.HitFlashDuration > UE_SMALL_NUMBER
				? Playback.HitFlashTimeRemaining / Config.HitFlashDuration : 0.0f;
			const bool bAttackActive = Combat.AttackState == EASMassMonsterAttackState::Windup
				|| Combat.AttackState == EASMassMonsterAttackState::Executing;
			const float AttackTime = static_cast<float>(FMath::Max(0.0, ServerTime - Combat.AttackStartTimeSeconds));
			const bool bAttackInProgress = bTimedRangedAttack
				? Combat.AttackState == EASMassMonsterAttackState::Windup
					|| (Combat.AttackState == EASMassMonsterAttackState::Recovering && AttackTime < AttackPlaybackWindow)
				: AttackTime < AttackPlaybackWindow || (MeleeConfig && bAttackActive);
			const bool bControlActive = Reaction.IsControlActive(ServerTime);
			const bool bAttackPlaying = AttackDuration > UE_SMALL_NUMBER && (Combat.AttackStartTimeSeconds > 0.0 || bAttackActive)
				&& bAttackInProgress && !Playback.bAttackInterrupted && !bControlActive;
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
			const bool bWaitingForIdle = bWasWalking && Clip == EASMassMonsterVATClip::Idle
				&& !bAttackStarted && !bAttackActive && !bReactionChanged && !bDamageReceived && !bControlActive;
			Playback.WalkStopElapsedSeconds = bWaitingForIdle
				? Playback.WalkStopElapsedSeconds + DeltaTime : 0.0f;
			if (bWaitingForIdle && Playback.WalkStopElapsedSeconds < WalkToIdleDelay)
			{
				Clip = EASMassMonsterVATClip::Walk;
			}
			const FAnimToTextureAnimInfo& Frames = VAT.Animations[Config.GetVATAnimationIndex(Clip)];
			const float Duration = GetClipDuration(Frames, VAT.SampleRate);
			const bool bIdle = Clip == EASMassMonsterVATClip::Idle;
			const bool bLoop = bIdle || Clip == EASMassMonsterVATClip::Walk
				|| Clip == EASMassMonsterVATClip::Run || Clip == EASMassMonsterVATClip::DownedLoop;
			const float AnimationAdvance = Clip == EASMassMonsterVATClip::Walk ? WalkAdvance
				: DeltaTime * (bIdle ? Playback.IdlePlayRate : 1.0f);
			const float StartTime = bIdle ? Duration * Playback.IdleStartFraction : 0.0f;
			const bool bContinueClip = Playback.Clip == Clip && (bHadPreviousFrame || !bIdle);
			const float Elapsed = ExplicitTime.IsSet() ? ExplicitTime.GetValue()
				: Clip == EASMassMonsterVATClip::Attack
					? AttackTime * AttackDuration / FMath::Max(UE_SMALL_NUMBER, AttackPlaybackWindow)
					: (bContinueClip ? Playback.PlaybackTime + AnimationAdvance : StartTime);
			UpdateBlend(Playback, Config, Clip, ExplicitVisual, bHadPreviousFrame, DeltaTime);
			Playback.Clip = Clip;
			Playback.PlaybackTime = bLoop && Duration > UE_SMALL_NUMBER
				? FMath::Fmod(Elapsed, Duration)
				: FMath::Clamp(Elapsed, 0.0f, Duration);
			Playback.Frame = FMath::Min(Frames.StartFrame + Playback.PlaybackTime * VAT.SampleRate,
				static_cast<float>(Frames.EndFrame));

			const FMassRepresentationFragment& Representation = Representations[It];
			const int32 MeshIndex = Representation.StaticMeshDescHandle.ToIndex();
			if (Representation.CurrentRepresentation == EMassRepresentationType::StaticMeshInstance
				&& MeshInfos.IsValidIndex(MeshIndex))
			{
				FMassInstancedStaticMeshInfo& MeshInfo = MeshInfos[MeshIndex];
				if (FMassLODSignificanceRange* Batch = MeshInfo.GetLODSignificanceRange(LODs[It].LODSignificance))
				{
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
		if (!Data || !IsValid(Data->GetISMComponent()))
		{
			continue;
		}
		constexpr int32 Stride = sizeof(FASMassMonsterVATCustomData) / sizeof(float);
		const auto UpdateIds = Data->GetUpdateInstanceIds();
		const int32 QueuedFloats = Data->GetStaticMeshInstanceCustomFloats().Num();
		const int32 QueuedInstances = QueuedFloats / Stride;
		if (!ensure(QueuedFloats % Stride == 0 && QueuedInstances <= UpdateIds.Num()))
		{
			continue;
		}
		const FObjectKey ComponentKey(Key);
		const uint64 EngineFrame = GFrameCounter;
		const int16 ComponentBatchRevision = Data->GetComponentInstanceIdTouchCounter();
		// The transform batch may already contain submissions from this engine frame.
		for (const FMassEntityHandle Entity : UpdateIds.RightChop(QueuedInstances))
		{
			FASMassMonsterVATPlaybackFragment* Playback = EntityManager.IsEntityValid(Entity)
				? EntityManager.GetFragmentDataPtr<FASMassMonsterVATPlaybackFragment>(Entity)
				: nullptr;
			if (!Playback)
			{
				Batch->AddBatchedCustomData(FASMassMonsterVATCustomData{}, {});
				continue;
			}

			FASMassMonsterVATRenderHistory& History = Playback->RenderHistory;
			if (History.EngineFrame == EngineFrame && History.Component == ComponentKey
				&& History.ComponentBatchRevision == ComponentBatchRevision)
			{
				// Mass applies the first row for an entity in each pending component batch.
				Batch->AddBatchedCustomData(FASMassMonsterVATCustomData{}, {});
				continue;
			}

			const auto* Config = EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterPresentationConfigFragment>(Entity);
			const UAnimToTextureDataAsset* Source = Config ? Config->VertexAnimation.Get() : nullptr;
			const FObjectKey SourceKey(Source);
			const FObjectKey AtlasKey(Source ? Source->VertexPositionTexture.Get() : nullptr);
			const FPrimitiveInstanceId* Id = Data->GetEntityPrimitiveToIdMap().Find(Entity);
			const int32 InstanceId = Id && Id->IsValid() && !Data->GetRemoveInstanceIds().Contains(Entity)
				? Id->GetAsIndex() : INDEX_NONE;
			const FASMassMonsterVATPoseSample CurrentPose{Playback->Frame, Playback->PreviousFrame, Playback->PreviousWeight};
			const bool bSameInstance = InstanceId != INDEX_NONE && History.Component == ComponentKey
				&& Source && History.Source == SourceKey && History.Atlas == AtlasKey
				&& (History.InstanceId == INDEX_NONE || InstanceId == History.InstanceId);
			const bool bRepeatSubmission = bSameInstance && History.EngineFrame == EngineFrame && History.bPreviousPoseValid;
			const bool bConsecutiveSubmission = bSameInstance && EngineFrame > 0 && History.EngineFrame == EngineFrame - 1;
			FASMassMonsterVATPoseSample PreviousPose = CurrentPose;
			if (bRepeatSubmission)
			{
				PreviousPose = History.PreviousPose;
			}
			else if (bConsecutiveSubmission)
			{
				PreviousPose = History.SubmittedPose;
			}

			Batch->AddBatchedCustomData(FASMassMonsterVATCustomData{CurrentPose.Frame, Playback->EnrageAmount,
				CurrentPose.BlendFrame, CurrentPose.BlendWeight, Playback->HitFlashAmount, PreviousPose}, {});
			History = {CurrentPose, PreviousPose, ComponentKey, SourceKey, AtlasKey, EngineFrame, InstanceId,
				ComponentBatchRevision, bRepeatSubmission || bConsecutiveSubmission};
		}
	}
}
