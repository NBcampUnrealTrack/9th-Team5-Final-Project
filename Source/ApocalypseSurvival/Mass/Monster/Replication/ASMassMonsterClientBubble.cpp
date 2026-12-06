#include "Mass/Monster/Replication/ASMassMonsterClientBubble.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterDeathExplosionFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "MassEntityQuery.h"
#include "MassEntityView.h"
#include "MassExecutionContext.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterClientBubble)

namespace
{
	constexpr float PositionSnapshotTolerance = 1.0f;
	constexpr float YawSnapshotToleranceRadians = 0.00436332313f;
	constexpr float MinimumInterpolationDuration = 0.05f;
	constexpr float MaximumInterpolationDuration = 0.5f;
	constexpr float DefaultInterpolationDuration = 0.1f;
	constexpr float TeleportSnapDistance = 1000.0f;

	float DequantizeHealthRatio(const uint16 HealthRatio)
	{
		return static_cast<float>(HealthRatio) / static_cast<float>(MAX_uint16);
	}

	float GetTransformYawRadians(const FTransform& Transform)
	{
		return FMath::DegreesToRadians(Transform.Rotator().Yaw);
	}
}

#if UE_REPLICATION_COMPILE_CLIENT_CODE
void FASMassMonsterClientBubbleHandler::PostReplicatedAdd(
	const TArrayView<int32> AddedIndices, const int32 /*FinalSize*/)
{
	auto AddRequirementsForSpawnQuery = [this](FMassEntityQuery& EntityQuery)
	{
		TransformHandler.AddRequirementsForSpawnQuery(EntityQuery);
		EntityQuery.AddRequirement<FASMassMonsterClientInterpolationFragment>(EMassFragmentAccess::ReadWrite);
	};

	auto CacheFragmentViewsForSpawnQuery = [this](FMassExecutionContext& ExecutionContext)
	{
		TransformHandler.CacheFragmentViewsForSpawnQuery(ExecutionContext);
	};

	auto SetSpawnedEntityData = [this](const FMassEntityView& EntityView,
		const FASMassMonsterReplicatedAgent& Agent, const int32 EntityIndex)
	{
		TransformHandler.SetSpawnedEntityData(EntityIndex, Agent.GetReplicatedPositionYawData());
		InitializeInterpolation(EntityView, Agent);
		ApplyVisualData(EntityView, Agent, false);
	};

	auto SetModifiedEntityData = [this](const FMassEntityView& EntityView,
		const FASMassMonsterReplicatedAgent& Agent)
	{
		QueueInterpolationSnapshot(EntityView, Agent);
		// 같은 NetID가 재진입하면 이미 끝난 전투 효과음은 재생하지 않는다.
		ApplyVisualData(EntityView, Agent, false);
	};

	PostReplicatedAddHelper(AddedIndices, AddRequirementsForSpawnQuery,
		CacheFragmentViewsForSpawnQuery, SetSpawnedEntityData, SetModifiedEntityData);
	TransformHandler.ClearFragmentViewsForSpawnQuery();
}

void FASMassMonsterClientBubbleHandler::PostReplicatedChange(
	const TArrayView<int32> ChangedIndices, const int32 /*FinalSize*/)
{
	auto SetModifiedEntityData = [this](const FMassEntityView& EntityView,
		const FASMassMonsterReplicatedAgent& Agent)
	{
		QueueInterpolationSnapshot(EntityView, Agent);
		ApplyVisualData(EntityView, Agent, true);
	};

	PostReplicatedChangeHelper(ChangedIndices, SetModifiedEntityData);
}

void FASMassMonsterClientBubbleHandler::InitializeInterpolation(const FMassEntityView& EntityView,
	const FASMassMonsterReplicatedAgent& Agent) const
{
	const FReplicatedAgentPositionYawData& PositionYaw = Agent.GetReplicatedPositionYawData();
	FASMassMonsterClientInterpolationFragment& Interpolation =
		EntityView.GetFragmentData<FASMassMonsterClientInterpolationFragment>();
	Interpolation.StartLocation = PositionYaw.GetPosition();
	Interpolation.TargetLocation = PositionYaw.GetPosition();
	Interpolation.StartYawRadians = PositionYaw.GetYaw();
	Interpolation.TargetYawRadians = PositionYaw.GetYaw();
	Interpolation.ElapsedSeconds = 0.0f;
	Interpolation.DurationSeconds = 0.0f;
	Interpolation.LastServerTimeSeconds = Agent.GetServerTimeSeconds();
	Interpolation.bInitialized = true;
}

void FASMassMonsterClientBubbleHandler::QueueInterpolationSnapshot(const FMassEntityView& EntityView,
	const FASMassMonsterReplicatedAgent& Agent) const
{
	FASMassMonsterClientInterpolationFragment* Interpolation =
		EntityView.GetFragmentDataPtr<FASMassMonsterClientInterpolationFragment>();
	FTransformFragment* TransformFragment = EntityView.GetFragmentDataPtr<FTransformFragment>();
	if (!Interpolation || !TransformFragment)
	{
		return;
	}

	const FReplicatedAgentPositionYawData& PositionYaw = Agent.GetReplicatedPositionYawData();
	const bool bDead = Agent.GetVisualData().HealthRatio == 0;
	const bool bPositionChanged = !PositionYaw.GetPosition().Equals(
		Interpolation->TargetLocation, PositionSnapshotTolerance);
	const bool bYawChanged = FMath::Abs(FMath::FindDeltaAngleRadians(
		Interpolation->TargetYawRadians, PositionYaw.GetYaw())) > YawSnapshotToleranceRadians;
	const bool bChargeEnded = Interpolation->Charge.Duration > 0.0f && Agent.GetVisualData().Charge.Duration <= 0.0f;
	if (!bDead && !bPositionChanged && !bYawChanged && !bChargeEnded)
	{
		return;
	}

	FTransform& CurrentTransform = TransformFragment->GetMutableTransform();
	const float CorrectionDistance = FVector::Dist(CurrentTransform.GetLocation(), PositionYaw.GetPosition());
	// 사망 클립을 시작하는 프레임에는 서버의 마지막 좌표를 사용한다.
	if (bDead || !Interpolation->bInitialized || CorrectionDistance >= TeleportSnapDistance)
	{
		CurrentTransform.SetLocation(PositionYaw.GetPosition());
		CurrentTransform.SetRotation(FQuat(FVector::UpVector, PositionYaw.GetYaw()));
		InitializeInterpolation(EntityView, Agent);
		return;
	}

	const float ServerInterval = Agent.GetServerTimeSeconds() - Interpolation->LastServerTimeSeconds;
	Interpolation->StartLocation = CurrentTransform.GetLocation();
	Interpolation->TargetLocation = PositionYaw.GetPosition();
	Interpolation->StartYawRadians = GetTransformYawRadians(CurrentTransform);
	Interpolation->TargetYawRadians = PositionYaw.GetYaw();
	Interpolation->ElapsedSeconds = 0.0f;
	Interpolation->DurationSeconds = ServerInterval > UE_SMALL_NUMBER
		? FMath::Clamp(ServerInterval, MinimumInterpolationDuration, MaximumInterpolationDuration)
		: DefaultInterpolationDuration;
	Interpolation->LastServerTimeSeconds = Agent.GetServerTimeSeconds();
}

void FASMassMonsterClientBubbleHandler::ApplyVisualData(const FMassEntityView& EntityView,
	const FASMassMonsterReplicatedAgent& Agent, const bool bPlayTransientAudio) const
{
	const FASReplicatedMonsterVisualData& VisualData = Agent.GetVisualData();
	if (FTransformFragment* Transform = EntityView.GetFragmentDataPtr<FTransformFragment>())
	{
		Transform->GetMutableTransform().SetScale3D(VisualData.VisualScale);
	}
	if (FASMassMonsterClientInterpolationFragment* Interpolation =
		EntityView.GetFragmentDataPtr<FASMassMonsterClientInterpolationFragment>();
		Interpolation && Interpolation->Charge != VisualData.Charge)
	{
		if (Interpolation->Charge.Duration <= 0.0f && VisualData.Charge.Duration > 0.0f)
		{
			const UWorld* World = GetWorld();
			if (World)
			{
				const AGameStateBase* GameState = World->GetGameState();
				const double ServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : Agent.GetServerTimeSeconds();
				const double InitialChargeTime = FMath::Max3(ServerTime,
					static_cast<double>(Agent.GetServerTimeSeconds()),
					static_cast<double>(VisualData.AttackStartServerTimeSeconds));
				Interpolation->ChargeServerClockOffset = InitialChargeTime - World->GetTimeSeconds();
			}
		}
		Interpolation->Charge = VisualData.Charge;
	}
	if (FASMassMonsterMovementAudioFragment* Audio = EntityView.GetFragmentDataPtr<FASMassMonsterMovementAudioFragment>())
	{
		Audio->SpawnGroupId = VisualData.AudioSpawnGroupId;
	}
	if (FASMassMonsterFogVisibilityFragment* FogState =
		EntityView.GetFragmentDataPtr<FASMassMonsterFogVisibilityFragment>())
	{
		FogState->bCombatRevealed = VisualData.bCombatRevealed;
	}

	bool bPlayDamageSound = false;
	FASMassMonsterReviveAudioState PreviousReviveAudio;
	if (FASMassMonsterHealthFragment* Health = EntityView.GetFragmentDataPtr<FASMassMonsterHealthFragment>())
	{
		PreviousReviveAudio = Health->ReviveAudio;
		bPlayDamageSound = bPlayTransientAudio && !Health->bDeathTimerStarted
			&& (VisualData.bAudioDead || Health->AudioHitSequence != VisualData.AudioHitSequence);
		Health->CurrentHealth = DequantizeHealthRatio(VisualData.HealthRatio);
		Health->AudioHitSequence = VisualData.AudioHitSequence;
		Health->bDeathTimerStarted = VisualData.bAudioDead;
		Health->ReviveAudio = VisualData.ReviveAudio;
	}

	bool bPlayAttackSound = false;
	if (FASMassMonsterCombatFragment* Combat =
		EntityView.GetFragmentDataPtr<FASMassMonsterCombatFragment>())
	{
		bPlayAttackSound = bPlayTransientAudio && Combat->AudioAttackSequence != VisualData.AudioAttackSequence;
		Combat->AudioAttackSequence = VisualData.AudioAttackSequence;
		Combat->AttackState = VisualData.AttackState;
		Combat->AttackSequence = VisualData.AttackSequence;
		Combat->AttackStartTimeSeconds = VisualData.AttackStartServerTimeSeconds;
	}

	if (FASMassMonsterVisualStateFragment* Animation = EntityView.GetFragmentDataPtr<FASMassMonsterVisualStateFragment>())
	{
		Animation->State = VisualData.AnimationState;
		Animation->StartTimeSeconds = VisualData.AnimationStartServerTimeSeconds;
		Animation->PlayRate = VisualData.AnimationPlayRate;
	}

	if (FASMassMonsterHitReactionFragment* HitReaction =
		EntityView.GetFragmentDataPtr<FASMassMonsterHitReactionFragment>())
	{
		HitReaction->Reaction = VisualData.ImpactReaction;
		HitReaction->ReactionSequence = VisualData.ImpactReactionSequence;
		HitReaction->DamageSequence = VisualData.DamageSequence;
	}

	bool bPlaySuicideWarning = false;
	const double WarningEnd = VisualData.SuicideWarningEndServerTimeSeconds;
	if (WarningEnd > 0.0)
	{
		if (FASMassMonsterDeathExplosionRuntimeFragment* Explosion =
			EntityView.GetFragmentDataPtr<FASMassMonsterDeathExplosionRuntimeFragment>())
		{
			bPlaySuicideWarning = Explosion->ExplosionTimeSeconds != WarningEnd;
			Explosion->ExplosionTimeSeconds = WarningEnd;
		}
	}

	const FASMassMonsterReviveAudioState& ReviveAudio = VisualData.ReviveAudio;
	const bool bPlayDowned = bPlayTransientAudio && PreviousReviveAudio.DownedSequence != ReviveAudio.DownedSequence;
	const bool bPlayGetUp = bPlayTransientAudio && PreviousReviveAudio.GetUpSequence != ReviveAudio.GetUpSequence;
	const bool bPlayReviveSuccess = bPlayTransientAudio
		&& PreviousReviveAudio.ReviveSuccessSequence != ReviveAudio.ReviveSuccessSequence;
	const bool bCastChanged = PreviousReviveAudio.CastEndServerTimeSeconds != ReviveAudio.CastEndServerTimeSeconds;
	if (!bPlayDamageSound && !bPlayAttackSound && !bPlaySuicideWarning
		&& !bPlayDowned && !bPlayGetUp && !bPlayReviveSuccess && !bCastChanged)
	{
		return;
	}
	UWorld* World = GetWorld();
	const FASMassMonsterConfigFragment* Config = EntityView.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>();
	if (!World || World->GetNetMode() != NM_Client || !Config || !Config->AudioProfile)
	{
		return;
	}
	const UASMassMonsterAudioProfile* Profile = Config->AudioProfile.Get();
	const FVector Location = Agent.GetReplicatedPositionYawData().GetPosition();
	if (bPlayAttackSound)
	{
		Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::Attack, Location);
	}
	if (bPlayDamageSound)
	{
		const EASMassMonsterAudioEvent Event = VisualData.bAudioDead
			? Profile->GetDeathEvent(ReviveAudio.bFinishedWhileDowned) : EASMassMonsterAudioEvent::Hit;
		Profile->PlayEventAtLocation(World, Event, Location);
	}
	if (bPlayDowned)
	{
		Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::Downed, Location);
	}
	if (bPlayGetUp)
	{
		Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::GetUp, Location);
	}
	if (bPlayReviveSuccess)
	{
		Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::ReviveSuccess, Location);
	}
	const AGameStateBase* GameState = World->GetGameState();
	const double ServerTime = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	if (bCastChanged)
	{
		if (UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>())
		{
			if (ReviveAudio.CastEndServerTimeSeconds > ServerTime)
			{
				Director->StartMassCastLoop(*Profile, EntityView.GetEntity(), Location,
					ReviveAudio.CastEndServerTimeSeconds - ServerTime);
			}
			else
			{
				Director->StopMassCastLoop(EntityView.GetEntity(), VisualData.HealthRatio == 0);
			}
		}
	}
	if (bPlaySuicideWarning)
	{
		Profile->PlaySuicideWarningAtLocation(World, Location, static_cast<float>(WarningEnd - ServerTime));
		Profile->PlaySuicideExplosionAtLocation(World, Location, static_cast<float>(WarningEnd - ServerTime));
	}
}
#endif

AASMassMonsterClientBubbleInfo::AASMassMonsterClientBubbleInfo(
	const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Serializers.Add(&MonsterSerializer);
}

void AASMassMonsterClientBubbleInfo::GetLifetimeReplicatedProps(
	TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	FDoRepLifetimeParams SharedParams;
	SharedParams.bIsPushBased = true;
	DOREPLIFETIME_WITH_PARAMS_FAST(AASMassMonsterClientBubbleInfo, MonsterSerializer, SharedParams);
}
