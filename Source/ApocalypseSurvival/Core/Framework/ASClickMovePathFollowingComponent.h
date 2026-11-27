#pragma once

#include "CoreMinimal.h"
#include "Navigation/PathFollowingComponent.h"
#include "ASClickMovePathFollowingComponent.generated.h"

class ACharacter;
class UASMassMonsterTargetQuerySubsystem;
namespace ASClickMove { struct FGoal; }

/**
 * 플레이어 컨트롤러의 길 따라가기 컴포넌트.
 *
 * 공격 이동, 상호작용 접근 같은 일반 이동(SimpleMoveTo)은 엔진 기본 동작 그대로 처리한다.
 * 클릭 이동(RequestClickMove)에만 아래 규칙을 더한다.
 *
 *  - 경유점: 반경 안에 들어오거나 지나치면 다음 구간으로 넘어간다. 진행 방향 전환은 즉시 한다.
 *  - 몬스터 회피: 매 평가마다 진행 방향 주변 여러 방향을 시험해, 몬스터와 벽에 덜 막히면서
 *    목적지 쪽으로 가는 방향을 고른다. 이전 평가의 상태를 거의 이어 쓰지 않으므로(좌우 선호만 잠깐 기억)
 *    목적지가 바뀌거나 몬스터에 붙어 있어도 끊기지 않는다.
 *  - 막힘: 피할 틈이 없으면 원래 방향으로 계속 민다(몬스터 몸에 비비며 미끄러짐). 틈이 생기면 바로 지나간다.
 *    이동을 스스로 끝내지 않는다. 새 클릭이나 정지 명령이 올 때까지 계속 시도한다.
 *  - 목적지에 몬스터가 서 있으면, 그 몬스터에 닿은 시점에 도착으로 처리한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASClickMovePathFollowingComponent : public UPathFollowingComponent
{
	GENERATED_BODY()

public:
	UASClickMovePathFollowingComponent();

	/** ASClickMove::ResolveGoal 이 만든 목적지로 이동을 시작한다. 진행 중인 이동은 대체된다. */
	FAIRequestID RequestClickMove(const ASClickMove::FGoal& Goal);
	/** 진행 중인 클릭 이동만 멈춘다. 다른 이동은 건드리지 않는다. */
	void AbortClickMove();
	bool IsClickMoving() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual bool HasReachedCurrentTarget(const FVector& CurrentLocation) const override;
	virtual bool UpdateBlockDetection() override;

private:
	/** 엔진이 매 틱 계산한 이동 입력(경유점 방향)을 받아 몬스터 회피 방향으로 고친다. */
	void HandlePostProcessMove(UPathFollowingComponent* Component, FVector& MoveInput);
	void HandleRequestFinished(FAIRequestID RequestId, const FPathFollowingResult& Result);

	/** Direction 으로 Distance 만큼 갈 때 몬스터·벽에 막히기 전까지 갈 수 있는 거리. */
	double MeasureFreeDistance(const ACharacter& Character, const UASMassMonsterTargetQuerySubsystem* Monsters,
		const FVector& Direction, double Distance, FVector* OutBlockerNormal = nullptr) const;
	/** 막혀 있으면 더 나은 방향을 돌려준다. 막혀 있지 않으면 Desired 를 그대로 돌려준다. */
	FVector ChooseSteeringDirection(const ACharacter& Character, const UASMassMonsterTargetQuerySubsystem* Monsters,
		const FVector& Desired, double LookAhead, double Now);
	/** 목적지를 몬스터가 차지하고 있고 그 몬스터에 이미 닿았으면 true. */
	bool IsTouchingGoalOccupant(const ACharacter& Character, const UASMassMonsterTargetQuerySubsystem* Monsters) const;

	ACharacter* GetClickMoveCharacter() const;
	void DrawDebug(const ACharacter& Character, const FVector& Desired, const FVector& Chosen, double LookAhead) const;

	FAIRequestID ClickRequestId = FAIRequestID::InvalidRequest;
	FVector ClickGoal = FVector::ZeroVector;

	/** 회피 방향을 다시 계산할 시각. 계산 사이에는 마지막 결과를 쓴다. */
	double NextSteeringTime = 0.0;
	/** 마지막으로 고른 회피 방향(월드). 직진 중이면 ZeroVector. */
	FVector SteeringDirection = FVector::ZeroVector;
	/** 마지막으로 돌아간 쪽(+1 오른쪽, -1 왼쪽, 0 없음)과 그 시각. 좌우로 흔들리지 않게 잠깐 유지한다. */
	int32 PreferredSide = 0;
	double PreferredSideTime = -1.0;
	/** 마지막으로 회피 방향을 쓴 시각. 회피 직후에만 경로 재탐색 필요 여부를 확인한다. */
	double LastAvoidTime = -1000.0;
	/** 다음 경유점이 벽 너머가 됐는지 확인할 시각. */
	double NextRepathCheckTime = 0.0;
	/** 목적지 점유 몬스터에 닿아 도착 처리해야 함. 경로 추종 도중이 아니라 틱 끝에서 끝낸다. */
	bool bFinishAtOccupiedGoal = false;
	/** 경로를 다시 찾아야 함. 틱 끝에서 처리한다. */
	bool bRepathRequested = false;
};
