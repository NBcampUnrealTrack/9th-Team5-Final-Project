#include "Mass/Monster/Replication/ASMassMonsterReplicator.h"

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterDeathExplosionFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Replication/ASMassMonsterClientBubble.h"
#include "Mass/Monster/Replication/ASMassMonsterReplicatedAgent.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "MassReplicationTransformHandlers.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterReplicator)

namespace
{
	uint16 QuantizeHealthRatio(const float CurrentHealth, const float MaxHealth)
	{
		const float Ratio = MaxHealth > 0.0f
			? FMath::Clamp(CurrentHealth / MaxHealth, 0.0f, 1.0f)
			: 0.0f;
		return static_cast<uint16>(FMath::RoundToInt(Ratio * static_cast<float>(MAX_uint16)));
	}
}

void UASMassMonsterReplicator::AddRequirements(FMassEntityQuery& EntityQuery)
{
	UE_LOG(LogApocalypseSurvival, Log,
		TEXT("[MassMonsterReplication] Replicator AddRequirements: Query=%p Replicator=%s"),
		&EntityQuery, *GetName());

	FMassReplicationProcessorPositionYawHandler::AddRequirements(EntityQuery);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterChargeRuntimeFragment>(EMassFragmentAccess::ReadOnly,
		EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterMovementAudioFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadOnly,
		EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FASMassMonsterDeathExplosionRuntimeFragment>(EMassFragmentAccess::ReadOnly,
		EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
}

void UASMassMonsterReplicator::ProcessClientReplication(FMassExecutionContext& Context,
	FMassReplicationContext& ReplicationContext)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	if (!bLoggedProcessEntry)
	{
		bLoggedProcessEntry = true;
		UE_LOG(LogApocalypseSurvival, Log,
			TEXT("[MassMonsterReplication] Replicator ProcessClientReplication entered: Replicator=%s World=%s"),
			*GetName(), *GetNameSafe(&ReplicationContext.World));
	}

	FMassReplicationProcessorPositionYawHandler PositionYawHandler;
	FMassReplicationSharedFragment* ReplicationSharedFragment = nullptr;
	const FMassReplicationParameters* ReplicationParameters = nullptr;
	TConstArrayView<FTransformFragment> Transforms;
	TConstArrayView<FASMassMonsterChargeRuntimeFragment> ChargeRuntimes;
	TConstArrayView<FASMassMonsterHealthFragment> Healths;
	TConstArrayView<FASMassMonsterCombatFragment> Combats;
	TConstArrayView<FASMassMonsterRuntimeStatsFragment> RuntimeStats;
	TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions;
	TConstArrayView<FASMassMonsterMovementAudioFragment> MovementAudio;
	TConstArrayView<FASMassMonsterVisualStateFragment> VisualStates;
	TConstArrayView<FASMassMonsterDeathExplosionRuntimeFragment> Explosions;
	TArrayView<FMassReplicatedAgentFragment> ReplicatedAgents;
	const FASMassMonsterConfigFragment* MonsterConfig = nullptr;

	const double CurrentTime = ReplicationContext.World.GetTimeSeconds();
	auto GetActiveCharge = [&Healths, &Combats, &ChargeRuntimes](const int32 EntityIndex)
	{
		const EASMassMonsterAttackState State = Combats[EntityIndex].AttackState;
		return !ChargeRuntimes.IsEmpty() && Healths[EntityIndex].CurrentHealth > 0.0f
			&& (State == EASMassMonsterAttackState::Windup || State == EASMassMonsterAttackState::Executing)
			? ChargeRuntimes[EntityIndex].Trajectory
			: FASMassMonsterChargeTrajectory{};
	};
	auto BuildVisualData = [&Healths, &Combats, &RuntimeStats, &HitReactions, &VisualStates, &Explosions, &MovementAudio,
		&MonsterConfig, &Transforms, &GetActiveCharge, CurrentTime](const int32 EntityIndex)
	{
		FASReplicatedMonsterVisualData VisualData;
		const FASMassMonsterHealthFragment& Health = Healths[EntityIndex];
		const FASMassMonsterCombatFragment& Combat = Combats[EntityIndex];
		const FASMassMonsterRuntimeStatsFragment& RuntimeStat = RuntimeStats[EntityIndex];
		const float MaxHealth = RuntimeStat.bInitialized
			? RuntimeStat.MaxHealth
			: MonsterConfig->MaxHealth;
		VisualData.HealthRatio = QuantizeHealthRatio(Health.CurrentHealth, MaxHealth);
		VisualData.bCombatRevealed = Combat.AttackState != EASMassMonsterAttackState::Ready
			|| CurrentTime < Health.PlayerDamageRevealEndTimeSeconds;
		VisualData.AttackState = Combat.AttackState;
		VisualData.AttackSequence = Combat.AttackSequence;
		VisualData.AttackStartServerTimeSeconds = static_cast<float>(Combat.AttackStartTimeSeconds);
		VisualData.Charge = GetActiveCharge(EntityIndex);
		VisualData.VisualScale = Transforms[EntityIndex].GetTransform().GetScale3D();
		if (!VisualStates.IsEmpty())
		{
			const FASMassMonsterVisualStateFragment& Animation = VisualStates[EntityIndex];
			VisualData.AnimationState = Animation.State;
			VisualData.AnimationStartServerTimeSeconds = Animation.StartTimeSeconds;
			VisualData.AnimationPlayRate = Animation.PlayRate;
		}
		// Sequence와 마지막 반응 종류를 함께 보내 짧은 제어 반응이 복제 주기 사이에 끝나도 이벤트를 잃지 않는다.
		VisualData.ImpactReaction = HitReactions[EntityIndex].Reaction;
		VisualData.ImpactReactionSequence = HitReactions[EntityIndex].ReactionSequence;
		VisualData.DamageSequence = HitReactions[EntityIndex].DamageSequence;
		if (!MovementAudio.IsEmpty())
		{
			VisualData.AudioSpawnGroupId = MovementAudio[EntityIndex].SpawnGroupId;
		}
		if (const UASMassMonsterAudioProfile* Profile = MonsterConfig->AudioProfile.Get())
		{
			VisualData.AudioHitSequence = Health.AudioHitSequence;
			VisualData.AudioAttackSequence = Combat.AudioAttackSequence;
			VisualData.ReviveAudio = Health.ReviveAudio;
			VisualData.bAudioDead = Health.bDeathTimerStarted;
			if (Profile->SuicideWarningSound && !Explosions.IsEmpty())
			{
				const double ExplosionTime = Explosions[EntityIndex].ExplosionTimeSeconds;
				if (ExplosionTime > CurrentTime)
				{
					VisualData.SuicideWarningEndServerTimeSeconds = static_cast<float>(ExplosionTime);
				}
			}
		}
		return VisualData;
	};

	auto CacheViewsCallback = [&PositionYawHandler, &ReplicationSharedFragment,
		&ReplicationParameters, &Healths, &Combats, &RuntimeStats, &HitReactions, &VisualStates, &Explosions,
		&MovementAudio, &ReplicatedAgents, &MonsterConfig, &Transforms, &ChargeRuntimes](FMassExecutionContext& ExecutionContext)
	{
		PositionYawHandler.CacheFragmentViews(ExecutionContext);
		ReplicationSharedFragment = &ExecutionContext.GetMutableSharedFragment<FMassReplicationSharedFragment>();
		ReplicationParameters = &ExecutionContext.GetConstSharedFragment<FMassReplicationParameters>();
		Transforms = ExecutionContext.GetFragmentView<FTransformFragment>();
		ChargeRuntimes = ExecutionContext.GetFragmentView<FASMassMonsterChargeRuntimeFragment>();
		Healths = ExecutionContext.GetFragmentView<FASMassMonsterHealthFragment>();
		Combats = ExecutionContext.GetFragmentView<FASMassMonsterCombatFragment>();
		RuntimeStats = ExecutionContext.GetFragmentView<FASMassMonsterRuntimeStatsFragment>();
		HitReactions = ExecutionContext.GetFragmentView<FASMassMonsterHitReactionFragment>();
		MovementAudio = ExecutionContext.GetFragmentView<FASMassMonsterMovementAudioFragment>();
		VisualStates = ExecutionContext.GetFragmentView<FASMassMonsterVisualStateFragment>();
		Explosions = ExecutionContext.GetFragmentView<FASMassMonsterDeathExplosionRuntimeFragment>();
		ReplicatedAgents = ExecutionContext.GetMutableFragmentView<FMassReplicatedAgentFragment>();
		MonsterConfig = &ExecutionContext.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		check(ReplicationSharedFragment);
		check(ReplicationParameters);
		check(MonsterConfig);
	};

	auto AddEntityCallback = [&ReplicationSharedFragment, &PositionYawHandler, &BuildVisualData](
		FMassExecutionContext& ExecutionContext, const int32 EntityIndex,
		FASMassMonsterReplicatedAgent& ReplicatedAgent, const FMassClientHandle ClientHandle)
		-> FMassReplicatedAgentHandle
	{
		AASMassMonsterClientBubbleInfo& BubbleInfo =
			ReplicationSharedFragment->GetTypedClientBubbleInfoChecked<AASMassMonsterClientBubbleInfo>(ClientHandle);
		FASMassMonsterClientBubbleSerializer& Serializer = BubbleInfo.GetMonsterSerializer();

		PositionYawHandler.AddEntity(EntityIndex, ReplicatedAgent.GetReplicatedPositionYawDataMutable());
		ReplicatedAgent.GetServerTimeSecondsMutable() = static_cast<float>(ExecutionContext.GetWorld()->GetTimeSeconds());
		ReplicatedAgent.GetVisualDataMutable() = BuildVisualData(EntityIndex);
		return Serializer.GetBubble().AddAgent(ExecutionContext.GetEntity(EntityIndex), ReplicatedAgent);
	};

	auto ModifyEntityCallback = [&ReplicationSharedFragment, &ReplicationParameters, &PositionYawHandler,
		&ReplicatedAgents, &BuildVisualData, &ChargeRuntimes, &GetActiveCharge](FMassExecutionContext& ExecutionContext, const int32 EntityIndex,
		const EMassLOD::Type LOD, const double Time, const FMassReplicatedAgentHandle Handle,
		const FMassClientHandle ClientHandle)
	{
		FMassReplicatedAgentData& AgentData = ReplicatedAgents[EntityIndex].AgentData;
		const double UpdateInterval = ReplicationParameters->UpdateInterval[LOD];
		const bool bBeforeNextUpdate = Time - AgentData.LastUpdateTime < UpdateInterval;
		if (bBeforeNextUpdate && ChargeRuntimes.IsEmpty())
		{
			return;
		}

		AASMassMonsterClientBubbleInfo& BubbleInfo =
			ReplicationSharedFragment->GetTypedClientBubbleInfoChecked<AASMassMonsterClientBubbleInfo>(ClientHandle);
		FASMassMonsterClientBubbleHandler& Bubble = BubbleInfo.GetMonsterSerializer().GetBubble();
		// Forward charge start, path changes and cancellation without waiting for a movement snapshot.
		if (bBeforeNextUpdate && Bubble.GetAgentChecked(Handle).GetVisualData().Charge == GetActiveCharge(EntityIndex))
		{
			return;
		}
		const FReplicatedAgentPositionYawData PreviousPositionYaw =
			Bubble.GetAgentChecked(Handle).GetReplicatedPositionYawData();
		PositionYawHandler.ModifyEntity(Handle, EntityIndex, Bubble.GetTransformHandlerMutable());
		const FReplicatedAgentPositionYawData& CurrentPositionYaw =
			Bubble.GetAgentChecked(Handle).GetReplicatedPositionYawData();
		if (!CurrentPositionYaw.GetPosition().Equals(PreviousPositionYaw.GetPosition(),
			UE::Mass::Replication::PositionReplicateTolerance)
			|| FMath::Abs(FMath::FindDeltaAngleRadians(CurrentPositionYaw.GetYaw(),
				PreviousPositionYaw.GetYaw())) > UE::Mass::Replication::YawReplicateTolerance)
		{
			Bubble.GetAgentItem(Handle).Agent.GetServerTimeSecondsMutable() = static_cast<float>(Time);
		}
		Bubble.SetVisualData(Handle, BuildVisualData(EntityIndex));
		AgentData.LastUpdateTime = Time;
	};

	auto RemoveEntityCallback = [&ReplicationSharedFragment](FMassExecutionContext& ExecutionContext,
		const FMassReplicatedAgentHandle Handle, const FMassClientHandle ClientHandle)
	{
		AASMassMonsterClientBubbleInfo& BubbleInfo =
			ReplicationSharedFragment->GetTypedClientBubbleInfoChecked<AASMassMonsterClientBubbleInfo>(ClientHandle);
		BubbleInfo.GetMonsterSerializer().GetBubble().RemoveAgentChecked(Handle);
	};

	CalculateClientReplication<FASMassMonsterFastArrayItem>(Context, ReplicationContext,
		CacheViewsCallback, AddEntityCallback, ModifyEntityCallback, RemoveEntityCallback);
#endif
}
