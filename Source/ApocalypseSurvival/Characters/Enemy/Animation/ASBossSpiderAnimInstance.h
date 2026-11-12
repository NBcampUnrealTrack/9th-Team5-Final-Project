#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ASBossSpiderAnimInstance.generated.h"

class AASMonsterCharacter;

/**
 * 보스 스파이더의 기본 Locomotion/Turn 표현 데이터를 계산하는 Native AnimInstance.
 *
 * 실제 Actor 회전은 Gameplay 코드가 소유한다. 이 클래스는 이미 적용된 Yaw 변화와 캐릭터 상태를
 * 읽어 AnimBP가 Pose 선택과 Blend에 사용할 결과만 제공한다.
 */
UCLASS(Transient, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	/** 현재 XY 이동 속도. Idle/Walk 전환에서 사용한다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Locomotion")
	float GroundSpeed2D = 0.0f;

	/** MoveSpeedThreshold를 초과해 이동 중인지 나타낸다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Locomotion")
	bool bOwnerMoving = false;

	/** 복제된 Monster Dead 상태다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|State")
	bool bOwnerDead = false;

	/** 정지 상태에서 실제 Actor Yaw 변화가 Turn 기준을 넘었을 때만 true다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Turn")
	bool bTurnInPlaceActive = false;

	/** true면 오른쪽, false면 왼쪽 Turn Additive를 선택한다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Turn")
	bool bTurnInPlaceRight = false;

	/** 실제 Yaw 속도에 맞춘 Turn Animation 재생 배율이다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Turn")
	float TurnInPlacePlayRate = 1.0f;

	/** 관찰 및 튜닝을 위한 실제 Signed Yaw 속도(deg/s)다. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Boss Spider|Turn")
	float TurnYawRate = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Locomotion Settings",
		meta = (ClampMin = "0.0", Units = "cm/s"))
	float MoveSpeedThreshold = 10.0f;

	/** 비활성 상태에서 Turn Overlay를 시작하는 최소 Yaw 속도다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Turn Settings",
		meta = (ClampMin = "0.0", Units = "deg/s"))
	float TurnStartYawRate = 2.0f;

	/** 활성 상태에서 Turn Overlay를 종료하는 Yaw 속도다. Start보다 작게 두어 떨림을 막는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Turn Settings",
		meta = (ClampMin = "0.0", Units = "deg/s"))
	float TurnStopYawRate = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Turn Settings",
		meta = (ClampMin = "0.01", Units = "deg/s"))
	float TurnReferenceYawRate = 46.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Turn Settings",
		meta = (ClampMin = "0.01"))
	float TurnMinPlayRate = 0.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Turn Settings",
		meta = (ClampMin = "0.01"))
	float TurnMaxPlayRate = 2.0f;

private:
	void RefreshOwnerCache();
	void ResetRuntimeState();
	void ClearTurnOutput();

	TWeakObjectPtr<AASMonsterCharacter> BossCharacter;
	float PreviousActorYaw = 0.0f;
	bool bHasPreviousActorYaw = false;
};
