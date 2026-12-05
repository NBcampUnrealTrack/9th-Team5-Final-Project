#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "ASCharacterMovementComponent.generated.h"

class USkeletalMeshComponent;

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
 *    구르기, 돌진, 넉백은 경로를 따르지 않아서 내비메시 밖까지 몸이 나갈 수 있다. 플레이어의 모든 이동을 내비메시에서
 *    as.Move.NavLeash 안으로 제한한다. 넘어가는 이동은 내비메시 가장자리를 따라 미끄러지게 바꾼다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	/** 이번 프레임 이동에 즉시 방향 전환을 적용한다. 클릭 이동 컴포넌트가 매 프레임 호출한다. */
	void SetClickMoveInstantTurn(bool bEnable);
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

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
	virtual bool CanStepUp(const FHitResult& Hit) const override;

private:
	friend class FASClickMoveSavedMove;

	/** 즉시 방향 전환을 쓸 수 있는 상태인가(지면 보행, 루트 모션 없음 등). */
	bool CanUseInstantTurn() const;

	/** 플레이어가 내비메시에서 as.Move.NavLeash 보다 멀어지는 이동이면, 그 안에 남도록 바꾼 이동을 돌려준다. */
	FVector ConstrainDeltaToNavigation(const FVector& Delta) const;

	void ClearProneTraversalVisualOffset();
	void ApplyProneTraversalVisualOffset(UWorld* World, ELevelTick TickType, float DeltaSeconds);

	TWeakObjectPtr<USkeletalMeshComponent> ProneTraversalVisualMesh;
	FVector AppliedProneMeshOffset = FVector::ZeroVector;
	FVector MeshLocationWithProneOffset = FVector::ZeroVector;

	/** 다음 이동에 쓸 값(로컬 입력). ControlledCharacterMove 가 꺼내 쓰고 비운다. */
	bool bPendingInstantTurn = false;
	/** 지금 시뮬레이션 중인 이동에 적용되는 값. 로컬 이동, 저장 이동 재생, 서버 재현이 모두 이 값을 본다. */
	bool bActiveInstantTurn = false;
};
