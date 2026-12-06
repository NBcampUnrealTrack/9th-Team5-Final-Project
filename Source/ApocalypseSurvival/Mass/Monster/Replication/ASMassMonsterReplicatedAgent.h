#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Engine/NetSerialization.h"
#include "Mass/Monster/Data/ASMassMonsterTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterChargeFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "MassClientBubbleHandler.h"
#include "MassReplicationTransformHandlers.h"
#include "MassReplicationTypes.h"
#include "ASMassMonsterReplicatedAgent.generated.h"

/**
 * 원격 클라이언트의 Mass 몬스터 표현에만 필요한 상태다.
 * AI, 타깃, 보상 등 서버 게임플레이 데이터는 포함하지 않는다.
 */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASReplicatedMonsterVisualData
{
	GENERATED_BODY()

	/** 서버 현재 체력 / 최대 체력을 0..65535 범위로 양자화한 값이다. 0은 사망 상태다. */
	UPROPERTY(Transient)
	uint16 HealthRatio = MAX_uint16;

	UPROPERTY(Transient)
	bool bCombatRevealed = false;

	/** 클라이언트가 현재 공격 표현 단계를 복원하기 위한 최소 상태다. */
	UPROPERTY(Transient)
	EASMassMonsterAttackState AttackState = EASMassMonsterAttackState::Ready;

	/** 공격 한 회마다 증가한다. 같은 상태에서 연속 공격해도 새 이벤트를 구분한다. */
	UPROPERTY(Transient)
	uint8 AttackSequence = 0;

	/** 서버 기준 공격 시작 시각. 늦게 수신한 애니메이션의 재생 위치를 보정한다. */
	UPROPERTY(Transient)
	float AttackStartServerTimeSeconds = 0.0f;

	UPROPERTY(Transient)
	FASMassMonsterChargeTrajectory Charge;

	/** Includes temporary size changes such as the haste support cue. */
	UPROPERTY(Transient)
	FVector_NetQuantize100 VisualScale = FVector::OneVector;

	/** 서버가 지정한 표현 상태와 재생 정보다. */
	UPROPERTY(Transient)
	EASMassMonsterVisualState AnimationState = EASMassMonsterVisualState::Automatic;

	UPROPERTY(Transient)
	double AnimationStartServerTimeSeconds = 0.0;

	UPROPERTY(Transient)
	float AnimationPlayRate = 1.0f;

	/** 마지막으로 서버가 실제 제어 반응을 적용한 종류. 클라이언트 표현 전용이다. */
	UPROPERTY(Transient)
	EASResolvedHitReaction ImpactReaction = EASResolvedHitReaction::VisualOnly;

	/** 실제 제어 반응마다 증가하는 1바이트 시퀀스. 동일 체력의 연속 경직도 표현할 수 있다. */
	UPROPERTY(Transient)
	uint8 ImpactReactionSequence = 0;

	UPROPERTY(Transient)
	uint8 DamageSequence = 0;

	UPROPERTY(Transient)
	uint16 AudioHitSequence = 0;

	UPROPERTY(Transient)
	uint16 AudioAttackSequence = 0;

	UPROPERTY(Transient)
	uint32 AudioSpawnGroupId = 0;

	UPROPERTY(Transient)
	FASMassMonsterReviveAudioState ReviveAudio;

	/** Audio for a countdown already in progress can be synchronized against server time. */
	UPROPERTY(Transient)
	float SuicideWarningEndServerTimeSeconds = 0.0f;

	/** 오디오 프로필이 있는 몬스터의 확정 사망. 양자화된 체력은 사망음 판정에 쓰지 않는다. */
	UPROPERTY(Transient)
	bool bAudioDead = false;
};

/** MassReplication Fast Array가 몬스터 한 개체에 대해 전송하는 데이터다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterReplicatedAgent : public FReplicatedAgentBase
{
	GENERATED_BODY()

	FASMassMonsterReplicatedAgent() = default;

	FASMassMonsterReplicatedAgent(const FMassNetworkID InNetID, const FMassEntityTemplateID InTemplateID)
		: FReplicatedAgentBase(InNetID, InTemplateID)
	{
	}

	const FReplicatedAgentPositionYawData& GetReplicatedPositionYawData() const
	{
		return PositionYaw;
	}

	FReplicatedAgentPositionYawData& GetReplicatedPositionYawDataMutable()
	{
		return PositionYaw;
	}

	const FASReplicatedMonsterVisualData& GetVisualData() const
	{
		return Visual;
	}

	FASReplicatedMonsterVisualData& GetVisualDataMutable()
	{
		return Visual;
	}

	float GetServerTimeSeconds() const
	{
		return ServerTimeSeconds;
	}

	float& GetServerTimeSecondsMutable()
	{
		return ServerTimeSeconds;
	}

private:
	UPROPERTY(Transient)
	FReplicatedAgentPositionYawData PositionYaw;

	UPROPERTY(Transient)
	FASReplicatedMonsterVisualData Visual;

	/** PositionYaw가 만들어진 서버 시간. 클라이언트 보간 구간을 결정하는 데 사용한다. */
	UPROPERTY(Transient)
	float ServerTimeSeconds = 0.0f;
};

/** Fast Array serializer에 들어가는 몬스터 단위 항목이다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterFastArrayItem : public FMassFastArrayItemBase
{
	GENERATED_BODY()

	FASMassMonsterFastArrayItem() = default;

	FASMassMonsterFastArrayItem(const FASMassMonsterReplicatedAgent& InAgent,
		const FMassReplicatedAgentHandle InHandle)
		: FMassFastArrayItemBase(InHandle)
		, Agent(InAgent)
	{
	}

	/** FMassFastArrayItemBase가 요구하는 replicated agent 타입 별칭이다. */
	typedef FASMassMonsterReplicatedAgent FReplicatedAgentType;

	UPROPERTY()
	FASMassMonsterReplicatedAgent Agent;
};
