#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassMonsterMeleeFragments.generated.h"

struct FASMassMonsterCombatFragment;

/** 근접 공격이 있는 종류에만 추가하는 개체별 방향 고정 상태다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterMeleeRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector AttackOrigin = FVector::ZeroVector;
	FVector LockedDirection = FVector::ForwardVector;
	FASTargetHandle LockedTarget;
};

/** 근접 공격이 있는 Archetype만 공유하는 읽기 전용 설정이다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassMonsterMeleeConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	/** 근접 공격을 시작한 뒤 서버 타격 판정까지 기다리는 시간이다. */
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0.0", Units = "s"))
	float WindupDuration = 0.55f;

	/** 타격 전 이 시간 동안은 방향 추적을 중단하고 마지막 방향을 고정한다. */
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0.0", Units = "s"))
	float DirectionLockTimeBeforeHit = 0.20f;

	/** 타격 후 이 시간이 지나면 다시 이동할 수 있다. 공격 쿨다운은 별도로 계산한다. */
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0.0", Units = "s"))
	float RecoveryDuration = 0.30f;

	/** 선딜 추적 구간의 최대 수평 회전 속도다. 0이면 최초 정면을 유지한다. */
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "0.0", Units = "deg/s"))
	float TrackingRotationRateDegrees = 540.0f;

	/** 고정 방향을 중심으로 실제 피해를 판정할 Cone의 전체 각도다. */
	UPROPERTY(EditAnywhere, Category = "Melee", meta = (ClampMin = "1.0", ClampMax = "360.0", Units = "deg"))
	float HitAngleDegrees = 90.0f;

	/** 소환 횟수를 모두 쓴 Summon 종류가 사용할 근접 공격 거리다. */
	UPROPERTY(EditAnywhere, Category = "Melee|Fallback", meta = (ClampMin = "0.0", Units = "cm"))
	float FallbackAttackRange = 180.0f;

	UPROPERTY(EditAnywhere, Category = "Melee|Fallback", meta = (ClampMin = "0.0"))
	float FallbackAttackPower = 5.0f;

	UPROPERTY(EditAnywhere, Category = "Melee|Fallback", meta = (ClampMin = "0.01", Units = "s"))
	float FallbackAttackCooldown = 1.2f;

	void Validate();
};

namespace ASMassMonsterMelee
{
	bool IsMovementLocked(const FASMassMonsterCombatFragment& Combat, double CurrentTime);

	/** 실제 근접 Processor와 자동화 테스트가 공유하는 2D Cone 판정이다. */
	APOCALYPSESURVIVAL_API bool IsPointInsideAttackCone(
		const FVector& TargetLocation,
		float TargetRadius,
		const FVector& Origin,
		const FVector& Direction,
		float Range,
		float FullAngleDegrees);
}
