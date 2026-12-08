#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "ASCharacterMovementComponent.generated.h"

class ANavigationData;
class USkeletalMeshComponent;
struct FNavLocation;

/**
 * 플레이어·몬스터 캐릭터 공용 이동 컴포넌트.
 *
 * 1) Mass 몬스터 몸체 충돌
 *    Mass 몬스터는 물리 충돌체가 없다. 지면 이동 중 Mass 몸체 스냅샷에 닿으면 그 지점에서 멈추고,
 *    엔진의 일반 충돌처럼 몸체 표면을 따라 미끄러진다(SlideAlongSurface). 몸체는 계단으로 오르지 않는다.
 *
 * 2) 클릭 이동 즉시 방향 전환
 *    클릭 이동 중에는 속도 크기는 유지하고 방향만 입력 방향으로 바로 바꾼다(RTS 조작감).
 *    네트워크 예측(클라이언트 저장 이동 → 서버 재현)에서도 같은 결과가 나오도록 FLAG_Custom_0 으로 보낸다.
 *
 * 3) 내비메시 이탈 제한
 *    구르기, 돌진, 넉백, 겹친 캐릭터 몸에서 밀려나기는 경로를 따르지 않아서 내비메시 밖까지 몸이 나갈 수 있다.
 *    플레이어와 몬스터(알 제외)의 이동을 자기 내비메시에서 as.Move.NavLeash 안으로 제한한다. 넘어가는 이동은 내비메시
 *    가장자리를 따라 미끄러지게 바꾼다. 이 컴포넌트를 거치지 않는 이동(SetActorLocation 으로 하는 돌진·넉백)은
 *    LimitMoveToNavigation 을 불러 같은 제한을 건다. 몬스터가 루트 모션으로 공중을 나는 도약은 제한하지 않는다
 *    (장애물 위를 넘어 플레이어 자리에 내려앉는 이동이다).
 *    이미 제한 거리보다 멀리 나가 있는 캐릭터는 돌아오는 이동은 되고, 지금보다 더 멀어지는 이동만 막는다.
 *    땅을 딛고 있는 몬스터는 발과 높이가 1m 넘게 다른 내비메시(다리 밑에서 본 다리 위 등)를 자기 내비메시로 보지 않는다.
 *
 * 4) 내비메시 밖에 남은 캐릭터 되돌리기 (서버)
 *    3)이 막지 못한 경우(순간 이동, 내비메시 밖 스폰 등)의 마지막 안전망이다.
 *    플레이어: 발이 내비메시에서 as.Move.NavReturn 보다 멀리 0.5초 넘게 남아 있으면, 벽을 지나지 않고 갈 수 있는
 *    가장 가까운 내비메시 위 자리로 옮긴다. 잡힘·던져짐·넉다운·경직·속박·쓰러짐·사망, 루트 모션 이동, 공중에서는 하지 않는다.
 *    몬스터(보스와 알 제외): 2초 넘게 남아 있으면 가장 가까운 내비메시 위 자리로 걸어가고, 3초 안에 못 돌아오면 그 자리로
 *    옮긴다. 몬스터는 내비메시에서 50cm 넘게 벗어나면 길찾기를 시작하지 못해서 스스로는 돌아오지 못한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	/** 이번 프레임 이동에 즉시 방향 전환을 적용한다. 클릭 이동 컴포넌트가 매 프레임 호출한다. */
	void SetClickMoveInstantTurn(bool bEnable);
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

	/**
	 * 이 컴포넌트를 거치지 않는 직선 이동(SetActorLocation 으로 하는 돌진, 넉백 등)에 내비메시 이탈 제한(위 3번)을 건다.
	 * 캡슐 중심을 From 에서 To 로 옮길 때 발이 내비메시에서 제한 거리 안에 남는 가장 먼 지점을 돌려준다.
	 * 줄였으면 bOutLimited 가 true 다. 이미 제한 거리보다 멀리 나가서 시작하는 이동은 지금보다 더 멀어지지만 않으면 된다
	 * (돌아올 수 있어야 한다).
	 * VerticalTolerance: 내비메시를 찾는 수직 범위(cm). 0 이면 평소 범위(250)다. 바닥 높이를 따라가지 않는 수평선으로
	 * 긴 이동을 미리 재 볼 때(돌진 예고 길이)는 경사만큼 크게 준다.
	 */
	FVector LimitMoveToNavigation(const FVector& From, const FVector& To, bool* bOutLimited = nullptr,
		double VerticalTolerance = 0.0) const;

	/**
	 * 내비메시는 벽에서 에이전트 반지름만큼 물러나 있어서, 벽을 향한 직선 이동은 벽에 닿기 조금 전에 위 제한에 먼저 걸린다.
	 * 벽 충돌을 따로 처리하는 이동(돌진의 벽 경직 등)은 내비메시 끝에서 멈추되, 멈춘 지점에서 이 거리(cm) 안에 벽이 있으면
	 * 벽에 부딪힌 것으로 처리한다. 벽에 비스듬히 달려드는 경우까지 덮는 값이다.
	 */
	static constexpr double NavLimitWallLookAhead = 120.0;

	/** 위와 같다. 캐릭터의 이동 컴포넌트가 이 클래스가 아니면 To 를 그대로 돌려준다. */
	static FVector LimitMoveToNavigation(const ACharacter& Character, const FVector& From, const FVector& To,
		bool* bOutLimited = nullptr, double VerticalTolerance = 0.0);

	/**
	 * 캡슐 중심을 From 에서 To 로 곧게 옮길 때 위 제한에 걸리지 않고 갈 수 있는 수평 거리(cm)를 돌려준다. 끝까지 갈 수 있으면
	 * From 과 To 의 수평 거리다. 옮기지 않고 묻기만 할 때 쓴다(돌진을 시작해도 되는지 AI 가 미리 본다).
	 */
	static double GetNavigableMoveDistance(const ACharacter& Character, const FVector& From, const FVector& To,
		double VerticalTolerance = 0.0);

	/**
	 * 서버 전용. 발이 내비메시 밖(as.Move.NavReturn 보다 멀리)에 있으면 가장 가까운 내비메시 위 자리로 바로 옮긴다.
	 * 스폰 직후에 부른다(스폰 위치 보정이 캐릭터를 내비메시 밖으로 밀어낼 수 있다). 내비메시 위에 있으면(옮긴 경우 포함) true.
	 * bAlsoFreeFromCharacters: 내비메시 위에 있어도 다른 캐릭터의 몸과 겹쳐 있으면, 벽을 지나지 않고 갈 수 있는 가장 가까운
	 * 빈 내비메시 위 자리로 옮긴다(겹친 채 태어난 몬스터는 서로 끼어 못 움직일 수 있다). 빈 자리가 없으면 그대로 둔다.
	 */
	bool SnapToNavigation(bool bAlsoFreeFromCharacters = false);

	/**
	 * 도약 착지처럼 캐릭터를 한 번에 옮겨 놓는 자리(땅 위의 점 = 발 위치)를 이 캐릭터가 걸을 수 있는 땅 위로 맞춘다.
	 * DesiredGround 가 같은 층의 내비메시에서 제한 거리 안이면 그대로 돌려준다. 아니면 DesiredGround 둘레 SearchRadius 안에서
	 * 가까운 원부터 내비메시 위의 자리를 찾고, 그 자리의 실제 바닥 높이로 맞춰 돌려준다. KeepAwayFrom 이 있으면 그 점에서
	 * 수평으로 KeepAwayDistance 안쪽인 자리는 쓰지 않는다(대상 캐릭터의 몸 위에 내려앉지 않게 한다).
	 * SearchRadius 가 0 이면 묻기만 한다(DesiredGround 가 쓸 수 있는 자리인가).
	 * 내비메시 제한을 받지 않는 캐릭터(알 등), 내비메시가 없는 맵, 이동 컴포넌트가 이 클래스가 아닌 캐릭터는
	 * DesiredGround 를 그대로 돌려주고 true 다. 쓸 자리가 없으면 false (OutGround 는 DesiredGround).
	 */
	static bool FindNavigableSpot(const ACharacter& Character, const FVector& DesiredGround, double SearchRadius,
		FVector& OutGround, const FVector* KeepAwayFrom = nullptr, double KeepAwayDistance = 0.0);

	/** 도약 착지 자리가 내비메시 밖일 때 FindNavigableSpot 으로 그 둘레에서 내비메시 위 자리를 찾는 반지름(cm). */
	static constexpr double NavLandingSearchRadius = 400.0;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void ControlledCharacterMove(const FVector& InputVector, float DeltaSeconds) override;
	virtual void MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags, const FVector& NewAccel) override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
	virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep,
		FHitResult* OutHit, ETeleportType Teleport) override;
	virtual bool ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit, const FQuat& NewRotation) override;
	virtual bool CanStepUp(const FHitResult& Hit) const override;

private:
	friend class FASClickMoveSavedMove;

	/** 내비메시 이탈 제한과 되돌리기를 받는 캐릭터의 종류. 알과 그 밖의 캐릭터(NPC 등)는 None 이다. */
	enum class ENavGuardRole : uint8 { None, Player, Monster, BossMonster };
	ENavGuardRole GetNavGuardRole() const;

	/** 즉시 방향 전환을 쓸 수 있는 상태인가(지면 보행, 루트 모션 없음 등). */
	bool CanUseInstantTurn() const;

	/** 이 캐릭터가 길찾기에 쓰는 내비 데이터(플레이어와 몬스터가 다르다). */
	const ANavigationData* GetNavGuardData(const FVector& Feet) const;

	/** 이 캐릭터의 발이 내비메시에서 벗어날 수 있는 수평 거리(cm). 0 이하면 제한하지 않는다. */
	double GetNavLeashDistance(const ANavigationData& NavData) const;

	/** 발이 내비메시에서 수평 Distance 안에 있는가. HalfHeight 는 내비메시를 찾는 수직 범위(cm)이고, 0 이면 평소 범위다. */
	bool IsWithinNavigation(const ANavigationData& NavData, const FVector& Feet, double Distance,
		FNavLocation* OutNearest = nullptr, double HalfHeight = 0.0) const;

	/**
	 * 내비메시에서 제한 거리보다 멀어지는 이동이면, 그 안에 남도록 바꾼 이동을 돌려준다(가장자리를 따라 미끄러진다).
	 * bKeepHeight 가 true 면 수평 이동이 줄어도 높이 변화는 그대로 둔다(겹친 몸에서 밀려나는 이동).
	 */
	FVector ConstrainDeltaToNavigation(const FVector& Delta, bool bKeepHeight = false) const;

	/** 서버 전용. 내비메시 밖에 남은 캐릭터를 가장 가까운 걸을 수 있는 자리로 되돌린다(위 4번). 매 틱 이동 뒤에 부른다. */
	void ReturnToNavigationIfStranded(float DeltaTime);
	void ReturnPlayerToNavigation(float DeltaTime, double Threshold);
	void ReturnMonsterToNavigation(float DeltaTime, double Threshold);

	/**
	 * 가장 가까운 내비메시 위 자리(캡슐이 설 수 있는 곳)를 찾아 그곳의 캡슐 중심을 돌려준다.
	 * SearchHalfHeight: 내비메시를 찾는 수직 범위(cm). bRequireClearPath: 지금 자리에서 벽을 지나지 않고 곧게 갈 수 있는 자리만.
	 * bAllowCharactersAtSpot: 그 자리에 다른 캐릭터가 서 있어도 된다(그쪽으로 걸어가기만 할 때).
	 * MaxCandidates: 세워 보는 자리 수의 상한. 0 이면 기본값(매 틱 부르는 되돌리기용).
	 */
	bool FindNavReturnLocation(const ANavigationData& NavData, FVector& OutCapsuleCenter, double SearchHalfHeight,
		bool bRequireClearPath, bool bAllowCharactersAtSpot = false, int32 MaxCandidates = 0) const;

	/** 서버 전용. 내비메시 위 자리로 바로 옮기고 이동을 멈춘다. 옮긴 거리(cm)를 돌려주고, 못 옮겼으면 음수다. */
	double TeleportToNavReturnLocation(const FVector& CapsuleCenter);

	void ClearProneTraversalVisualOffset();
	void ApplyProneTraversalVisualOffset(UWorld* World, ELevelTick TickType, float DeltaSeconds);

	TWeakObjectPtr<USkeletalMeshComponent> ProneTraversalVisualMesh;
	FVector AppliedProneMeshOffset = FVector::ZeroVector;
	FVector MeshLocationWithProneOffset = FVector::ZeroVector;

	/** 다음 이동에 쓸 값(로컬 입력). ControlledCharacterMove 가 꺼내 쓰고 비운다. */
	bool bPendingInstantTurn = false;
	/** 지금 시뮬레이션 중인 이동에 적용되는 값. 로컬 이동, 저장 이동 재생, 서버 재현이 모두 이 값을 본다. */
	bool bActiveInstantTurn = false;

	/** 내비메시 밖에 이어서 남아 있던 시간(초). 음수면 되돌릴 자리를 못 찾아 다시 찾기를 기다리는 중이다. */
	float NavReturnStrandedTime = 0.0f;
	/** 내비메시 위에 선 적이 있는가. 처음부터 내비메시 밖에서 시작한 플레이어(내비메시가 없는 맵 등)는 옮기지 않는다. */
	bool bNavReturnArmed = false;
	/** 몬스터가 내비메시로 걸어서 돌아가는 중인가, 그 목표 자리(캡슐 중심)와 그렇게 걸은 시간(초). */
	bool bNavReturnWalking = false;
	FVector NavReturnWalkTarget = FVector::ZeroVector;
	float NavReturnWalkTime = 0.0f;
	/** 지금 겹친 캐릭터 몸에서 밀려나는 이동(엔진의 ResolvePenetration) 안인가. 이 이동에도 내비메시 이탈 제한을 건다. */
	bool bResolvingPawnPenetration = false;
	/**
	 * 내비메시 위(제한 거리 안)에 선 적이 있는가. 그런 캐릭터만 "이미 밖이면 더 멀어지지 못한다" 규칙을 받는다.
	 * 처음부터 내비메시 밖에서 시작한 캐릭터(내비메시가 일부만 있는 맵 등)는 내비메시에 닿기 전까지 자유롭게 움직인다.
	 */
	mutable bool bNavGuardWasOnNavigation = false;

	/** GetNavGuardData 가 마지막으로 찾은 내비 데이터와 그 시각. 엔진의 에이전트 맞추기를 매 이동마다 다시 하지 않는다. */
	mutable TWeakObjectPtr<const ANavigationData> NavGuardDataCache;
	mutable double NavGuardDataCacheTime = -1.0;
	/**
	 * 걷는 중에 발이 내비메시에서 NavGuardConfirmedDistance 안임을 마지막으로 확인한 자리와 시각.
	 * 되돌리기 검사가 같은 자리(서 있는 캐릭터, 방금 이동 제한이 확인한 도착점)에서 내비메시를 다시 묻지 않게 한다.
	 */
	mutable FVector NavGuardConfirmedFeet = FVector::ZeroVector;
	mutable double NavGuardConfirmedTime = -1.0;
	mutable double NavGuardConfirmedDistance = 0.0;
	/** 이동 제한이 내비메시를 찾는 수직 범위(cm). 0 이면 평소 범위다. 공중이거나 다른 캐릭터의 몸 위에 서 있으면 넓힌다. */
	double GetNavGuardVerticalRange() const;
	/** 되돌리기 검사용: 발이 내비메시에서 Threshold 안인가. 위의 확인이 아직 쓸 만하면 다시 묻지 않는다. */
	bool IsWithinNavReturnThreshold(const ANavigationData& NavData, const FVector& Feet, double Threshold) const;
};
