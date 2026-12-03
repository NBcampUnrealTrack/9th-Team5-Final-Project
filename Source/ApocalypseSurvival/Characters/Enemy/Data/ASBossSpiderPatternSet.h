#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Engine/EngineTypes.h"
#include "ASBossSpiderPatternSet.generated.h"

class AASMonsterAttackIndicatorActor;
class AASBossSpiderCeilingWebTether;
class AASBossSpiderEgg;
class AASBossSpiderPoisonOrbRig;
class AASMonsterSlowFieldActor;
class AASBossSpiderStoneRupture;
class AASBossSpiderWebTrap;
class UAnimMontage;
class UGameplayEffect;
class UMaterialInterface;
class UNiagaraSystem;

/** 패턴을 예약하지 않고 수행하는 보스 스파이더 공통 전술 이동 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderTacticalMovementConfig
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Distance", meta = (ClampMin = "0.0", Units = "cm"))
    float CloseEnterDistance = 180.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Distance", meta = (ClampMin = "0.0", Units = "cm"))
    float CloseExitDistance = 320.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Distance", meta = (ClampMin = "0.0", Units = "cm"))
    float FarExitDistance = 600.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Distance", meta = (ClampMin = "0.0", Units = "cm"))
    float FarEnterDistance = 750.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Budget", meta = (ClampMin = "0.05", Units = "s"))
    float MaxDuration = 0.8f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Budget", meta = (ClampMin = "1.0", Units = "cm"))
    float MaxTravelDistance = 300.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Budget", meta = (ClampMin = "0.05", Units = "s"))
    float RepathInterval = 0.25f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Budget", meta = (ClampMin = "0.05", Units = "s"))
    float NoProgressTimeout = 0.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Disengage", meta = (ClampMin = "0.0", Units = "s"))
    float DisengageCooldown = 1.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Disengage", meta = (ClampMin = "1", ClampMax = "4"))
    int32 MaxConsecutiveSameMove = 1;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Strafe", meta = (ClampMin = "0.0", Units = "cm"))
    float StrafeDistance = 300.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tactical Movement|Path", meta = (ClampMin = "1.0", Units = "cm"))
    float AcceptanceRadius = 50.0f;
};

/** 패턴 외 일반 전투 상태에서 보스 스파이더의 몸체 회전을 제어하는 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderCombatFacingConfig
{
    GENERATED_BODY()

    /** 패턴 외 타깃 추적에서 이 각도 이상 벗어나면 몸체 회전을 시작한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "0.0", ClampMax = "180.0", Units = "deg"))
    float IdleTurnStartAngle = 25.0f;

    /** 타깃 추적 회전 중 이 각도 안으로 들어오면 정지한다. Start보다 작아야 한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "0.0", ClampMax = "180.0", Units = "deg"))
    float IdleTurnStopAngle = 8.0f;

    /** 패턴 외 타깃 추적의 최대 Yaw 회전 속도다. Turn Additive 재생 범위와 맞춘다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "1.0", Units = "deg/s"))
    float IdleTurnMaxYawRate = 90.0f;

    /** 타깃 추적 회전의 시작과 정지를 부드럽게 만드는 Yaw 각가속도다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "1.0"))
    float IdleTurnYawAcceleration = 360.0f;

    /** 회전 시작 뒤 작은 좌우 흔들림으로 방향이 즉시 뒤집히지 않게 하는 최소 유지시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "0.0", Units = "s"))
    float MinTurnCommitTime = 0.20f;

    /** Commit 중에도 반대편 오차가 이 값 이상이면 즉시 방향 전환을 허용한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Target Tracking", meta = (ClampMin = "0.0", ClampMax = "180.0", Units = "deg"))
    float ReverseTurnThreshold = 60.0f;

    /** 이 속도 이상이면 이동 중으로 판정한다. 유효한 타깃이 없을 때만 이동 방향 회전을 사용한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
    float MoveStartSpeed = 10.0f;

    /** 유효한 타깃 없이 이동할 때 이동 방향을 향하는 최대 속도다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Facing|Movement", meta = (ClampMin = "1.0", Units = "deg/s"))
    float MovingTurnRate = 180.0f;
};

/** 보스 스파이더 StateTree가 사용하는 패턴 선택·페이즈 정책이다. SelectionPolicyConfig에만 저장한다. */
USTRUCT(BlueprintType)
struct FASBossSpiderStateTreeConfig : public FASMonsterPatternSelectionConfig
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Timing", meta = (ClampMin = "0.05", Units = "s"))
    float DecisionInterval = 0.15f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Phase", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float PhaseTwoHealthPercent = 0.60f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float MajorPatternInterval = 13.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float WebTrapInterval = 8.0f;

	/** false면 첫 Major 패턴은 CeilingSlam이고, 성공할 때마다 선호 패턴을 교대한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns")
	bool bPreferEggSummonFirst = false;

	/** 독액 패턴 슬롯 (현재 PoisonOrb). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag FanPatternId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag ChargePatternId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag BasicMelee1PatternId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag BasicMelee2PatternId;

	/** 초근접 압박 누적 시 일반 풀보다 먼저 실행하는 커밋형 후방 도약이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag CloseEscapePatternId;

    /** 직전에 실제 시작한 패턴이 다시 선택될 때 적용할 가중치 배율이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Selection", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float SamePatternRepeatMultiplier = 0.25f;

    /** 최근 두 번째로 실제 시작한 패턴이 다시 선택될 때 적용할 가중치 배율이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Selection", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float RecentPatternRepeatMultiplier = 0.60f;

    /** 방향 정렬이 이 시간을 넘으면 선택을 폐기하고 전체 판단으로 복귀한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Selection", meta = (ClampMin = "0.05", Units = "s"))
    float MaxFacingDuration = 0.40f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Movement")
    FASBossSpiderTacticalMovementConfig TacticalMovement;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Movement")
    FASBossSpiderCombatFacingConfig CombatFacing;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
    FGameplayTag WebTrapPatternId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
    FGameplayTag EggSummonPatternId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
    FGameplayTag CeilingSlamPatternId;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Patterns", meta = (Categories = "Ability.Monster.Attack"))
    FGameplayTag CaptureChargePatternId;
};

/** 보스 스파이더 본체와 플레이어 캡슐의 일반 보행 중 겹침을 서버에서 해소하는 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderOverlapResolutionConfig
{
    GENERATED_BODY()

    /** 두 캡슐 반경 합산 뒤에 추가로 남길 수평 여유 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Overlap Resolution", meta = (ClampMin = "0.0", Units = "cm"))
    float PlayerSeparationPadding = 0.0f;

    /** 여러 플레이어와 동시에 겹칠 때 한 Tick 안에서 수행할 최대 분리 반복 횟수다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Overlap Resolution", meta = (ClampMin = "1", ClampMax = "4"))
    int32 MaxResolutionPasses = 1;
};

/**
 * 보스 스파이더의 회피 가능한 근접 평타 설정이다.
 * 타격은 AnimNotify의 Event.Skill.Hit에서만 실행하며, 판정 방향은 그 전에 고정한다.
 */
USTRUCT(BlueprintType)
struct FASBossSpiderMeleeConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Presentation")
    TObjectPtr<UAnimMontage> MontageOverride;

    /** Montage 재생 속도다. Hit Notify 도달시간 계산과 실제 재생이 반드시 이 값을 함께 사용한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Timing", meta = (ClampMin = "0.01"))
    float MontagePlayRate = 1.0f;

    /** Ability 시작 뒤 타깃을 추적할 시간이다. 이 시간이 끝나면 현재 보스 정면을 공격 방향으로 고정한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float FacingTrackingDuration = 0.35f;

    /** 방향 고정 뒤 타격 Notify까지 반드시 확보해야 하는 최소 회피 반응시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float MinimumFacingLockLeadTime = 0.25f;

    /**
     * AnimNotify를 기다릴 최소 안전 제한이다. 실제 제한은 Montage의 Event.Skill.Hit 예정 시각보다
     * 충분히 늦도록 런타임에서 보정한다. Notify 누락 시 Ability가 영구 정지하지 않게 한다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Timing", meta = (ClampMin = "0.05", Units = "s"))
    float MaxHitWaitTime = 1.5f;

    /** 타격 Notify 뒤 방향을 고정한 채 유지하는 후딜이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.6f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Facing", meta = (ClampMin = "0.005", Units = "s"))
    float FacingUpdateInterval = 0.02f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Facing", meta = (ClampMin = "0.0", Units = "deg/s"))
    float FacingTurnRate = 360.0f;

    /** 고정 방향 Cone 판정의 반경이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Hit", meta = (ClampMin = "1.0", Units = "cm"))
    float HitRadius = 200.0f;

    /** 고정 방향 Cone 판정의 전체 각도다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Hit", meta = (ClampMin = "1.0", ClampMax = "360.0", Units = "deg"))
    float HitAngleDegrees = 105.0f;

    /** 보스 원점에서 고정 방향으로 판정 중심을 옮기는 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Hit", meta = (Units = "cm"))
    float AttackOriginForwardOffset = 80.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Damage")
    TSubclassOf<UGameplayEffect> DamageEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Damage", meta = (ClampMin = "0.0"))
    float BaseDamage = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Damage", meta = (ClampMin = "0.0"))
    float AttackPowerScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Basic Melee|Damage")
    EASImpactPreset ImpactPreset = EASImpactPreset::Standard;
};

/**
 * 빠른 플레이어가 초근접을 유지할 때 보스가 확정적으로 거리를 만드는 커밋형 후방 도약 설정이다.
 * 일반 가중 풀에는 들어가지 않으며, 누적 압박 조건과 전용 쿨다운을 만족할 때만 우선 선택한다.
 */
USTRUCT(BlueprintType)
struct FASBossSpiderCloseEscapeConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    /** 이 표면 거리 안에 들어오면 초근접 압박 시간을 누적하기 시작한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Pressure", meta = (ClampMin = "0.0", Units = "cm"))
    float PressureEnterDistance = 120.0f;

    /** 압박 누적 중 이 표면 거리 밖으로 나가면 누적을 초기화한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Pressure", meta = (ClampMin = "0.0", Units = "cm"))
    float PressureExitDistance = 220.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Pressure", meta = (ClampMin = "0.0", Units = "s"))
    float RequiredPressureDuration = 1.25f;

    /** 실제 CloseEscape 시작 시점부터 다시 사용할 수 있을 때까지의 전용 쿨다운이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Pressure", meta = (ClampMin = "0.0", Units = "s"))
    float EscapeCooldown = 6.0f;

    /** 타깃 반대 방향으로 이동할 수 있는 목표 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Movement", meta = (ClampMin = "1.0", Units = "cm"))
    float TravelDistance = 500.0f;

    /** 장애물 때문에 이 거리도 확보할 수 없으면 도약을 시작하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Movement", meta = (ClampMin = "0.0", Units = "cm"))
    float MinimumTravelDistance = 180.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Movement", meta = (ClampMin = "0.05", Units = "s"))
    float TravelDuration = 0.60f;

    /** 0이면 지면을 따라 뒤로 이동하고, 양수면 JumpForce 포물선 높이로 사용한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Movement", meta = (ClampMin = "0.0", Units = "cm"))
    float ArcHeight = 140.0f;

    /** 사전 캡슐 Sweep의 충돌 지점에서 추가로 남기는 안전 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Safety", meta = (ClampMin = "0.0", Units = "cm"))
    float BlockerSafetyPadding = 20.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Safety")
    TEnumAsByte<ECollisionChannel> BlockerTraceChannel = ECC_Visibility;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.35f;

    /** 설정하면 도약 후 전방 반격으로 이어지고 일반 AI도 근접 압박을 누적한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Counter")
    TObjectPtr<UAnimMontage> CounterMontage;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Counter")
    TSubclassOf<UGameplayEffect> CounterDamageEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Counter", meta = (ClampMin = "1.0", Units = "cm"))
    float CounterRadius = 280.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Counter", meta = (ClampMin = "1.0", ClampMax = "360.0", Units = "deg"))
    float CounterAngleDegrees = 100.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Close Escape|Counter", meta = (ClampMin = "0.0"))
    float CounterAttackPowerScale = 1.35f;
};

/** 보스 스파이더의 일반/포획 돌진에 공통으로 쓰는 서버 권한 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderChargeConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    /** 인디케이터가 표시되고 보스가 방향을 잠그는 시간. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "s"))
    float WindupTime = 0.6f;

    /** Action Montage의 Launch 시작 뒤 실제 C++ 이동과 타격 판정을 시작하기까지의 지연이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "s"))
    float MovementStartDelay = 0.27f;

    /** 이동이 끝난 뒤 방향을 고정한 채 유지하는 Ability 내부 후딜. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 1.2f;

    /** 양수면 월드 벽도 검사하고 벽에 막힌 돌진의 후딜을 이 시간까지 연장한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "0.0", Units = "s"))
    float WallImpactRecoveryTime = 0.0f;

    /** 타깃과 가까워도 유지할 최소 실제 이동 거리. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "cm"))
    float MinTravelDistance = 1100.0f;

    /** 타깃이 멀어도 넘지 않는 최대 실제 이동 거리. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "1.0", Units = "cm"))
    float MaxTravelDistance = 1600.0f;

    /** 잠근 타깃 중심을 얼마나 지나갈지 결정하는 여유 거리. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "cm"))
    float TargetOvershootDistance = 150.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "1.0", Units = "cm/s"))
    float MoveSpeed = 1800.0f;

    /** 보스의 실제 캡슐 반경에 더할 이동 중 타격 여유 반경. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "cm"))
    float HitPadding = 40.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.005", Units = "s"))
    float StepInterval = 0.02f;

    /** 이동 종료로 간주할 남은 전진 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge", meta = (ClampMin = "0.0", Units = "cm"))
    float CompletionTolerance = 1.0f;

    /** ChargeBlocker만 경로 종료 원인으로 쓰는 전용 Trace Channel이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision")
    TEnumAsByte<ECollisionChannel> BlockerTraceChannel = ECC_GameTraceChannel2;

    /** 바닥 높이 보정에만 쓰는 Trace Channel이다. 이동 차단 판정에는 사용하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision")
    TEnumAsByte<ECollisionChannel> GroundTraceChannel = ECC_Visibility;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "0.0", Units = "cm"))
    float GroundTraceStartHeight = 1000.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "1.0", Units = "cm"))
    float GroundTraceDepth = 5000.0f;

    /** 지면 ImpactPoint에서 캡슐 바닥에 남길 여유 높이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "0.0", Units = "cm"))
    float GroundClearance = 1.5f;

    /** 종료 뒤 플레이어 캡슐과 겹칠 때 보스 캡슐 사이에 남길 최소 여유다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "0.0", Units = "cm"))
    float EndOverlapSafetyPadding = 8.0f;

    /**
     * 기존 BP OverlapGuard처럼 일반 보행 중 겹침을 해소하는 컴포넌트의 이름이다.
     * Charge 이동 중에는 해당 컴포넌트 Tick을 멈추고, 종료 위치에서만 C++가 겹침을 보정한다.
     * None이면 기존 Guard를 건드리지 않는다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision")
    FName OverlapGuardComponentName = TEXT("OverlapGuard");

    /** 외부 이동 보정이 Charge 진행을 막아도 Ability가 고착되지 않도록 예상 이동 시간에 더할 여유다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Collision", meta = (ClampMin = "0.0", Units = "s"))
    float MovementTimeoutGrace = 0.15f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Damage")
    TSubclassOf<UGameplayEffect> DamageEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Damage", meta = (ClampMin = "0.0"))
    float BaseDamage = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Damage", meta = (ClampMin = "0.0"))
    float AttackPowerScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Damage")
    EASImpactPreset ImpactPreset = EASImpactPreset::Heavy;

    /** 돌진 피해가 정상 적용된 플레이어를 진행 방향으로 밀어내는 수평 거리다. 0이면 넉백하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Knockback", meta = (ClampMin = "0.0", Units = "cm"))
    float PlayerKnockbackDistance = 600.0f;

    /** 플레이어 돌진 넉백 Root Motion의 재생 시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Knockback", meta = (ClampMin = "0.05", Units = "s"))
    float PlayerKnockbackDuration = 0.35f;

    /** 플레이어가 돌진에 맞았을 때 포물선으로 떠오르는 높이다. 0이면 지면을 따라 밀려난다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Knockback", meta = (ClampMin = "0.0", Units = "cm"))
    float PlayerKnockbackHeight = 120.0f;

    /** CaptureCharge에서는 이 Effect로 추가 디버프를 적용한다. 일반 Charge는 비워 둔다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Charge|Status")
    TSubclassOf<UGameplayEffect> OnHitStatusEffectClass;

    /** 공용 Charge Indicator가 표시할 레인 폭. 0이면 보스 캡슐 반경과 HitPadding으로 계산한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Telegraph", meta = (ClampMin = "0.0", Units = "cm"))
    float IndicatorWidth = 0.0f;

    /** 공통 복제형 공격 인디케이터 Class. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Telegraph")
    TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;
};

/** 보스 스파이더 전방 부채꼴 공격의 서버 권한 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderFanConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    /** 부채꼴 예고와 방향 잠금 시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "0.0", Units = "s"))
    float WindupTime = 1.8f;

    /** Action Section 시작 뒤 실제 Cone 피해와 Impact Cue를 실행하기까지의 지연이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "0.0", Units = "s"))
    float ActionHitDelay = 0.15f;

    /** Action Section 전체 길이. 이 시간이 끝난 뒤 Native Recovery 단계로 전환한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "0.0", Units = "s"))
    float ActionDuration = 0.9f;

    /** 타격 뒤 방향을 유지하는 Ability 내부 후딜이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.55f;

    /** 실제 Cone 피해 판정과 Sector Indicator의 반경이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "1.0", Units = "cm"))
    float SectorRadius = 350.0f;

    /** 실제 Cone 피해 판정과 Sector Indicator의 전체 각도다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "1.0", ClampMax = "360.0", Units = "deg"))
    float SectorAngleDegrees = 110.0f;

    /** VFX_Mouth 소켓을 지면 높이에 투영해 잠근 Fan 원점의 전방 오프셋이다. Indicator와 Cone 피해가 이 동일한 XY 원점을 쓴다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Origin", meta = (Units = "cm"))
    float AttackOriginForwardOffset = 0.0f;

    /** TrackTarget FacingPolicy일 때만 쓰는 방향 갱신 간격이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan", meta = (ClampMin = "0.005", Units = "s"))
    float FacingUpdateInterval = 0.02f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Damage")
    TSubclassOf<UGameplayEffect> DamageEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Damage", meta = (ClampMin = "0.0"))
    float BaseDamage = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Damage", meta = (ClampMin = "0.0"))
    float AttackPowerScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Damage")
    EASImpactPreset ImpactPreset = EASImpactPreset::Standard;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Fan|Status")
    TSubclassOf<UGameplayEffect> OnHitStatusEffectClass;

    /** Sector 시각화만 담당하는 복제 Indicator Class다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Telegraph")
    TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;
};

/** 보스 스파이더의 독액 구슬 회전 레이저 패턴 설정이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderPoisonOrbConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    static constexpr int32 MinOrbCount = 3;
    static constexpr int32 MaxOrbCount = 8;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "3", ClampMax = "8"))
    int32 OrbCount = 4;

    /** 구슬 궤도 반경 = max(캡슐 반경, 메시 발자국 반경) + 이 값. 구슬이 몸 · 다리에 가리지 않게 한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.0", Units = "cm"))
    float OrbitClearance = 40.0f;

    /** 발 높이 기준으로 벽 Sweep과 구슬 및 레이저 렌더 높이를 정한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "10.0", Units = "cm"))
    float BeamHeight = 90.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.0"))
    float OrbScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.0", Units = "s"))
    float OrbSpawnTime = 0.4f;

    /** 시전 시작부터 웅덩이 표면에 구슬이 맺히기 시작할 때까지의 시간. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.0", Units = "s"))
    float OrbRiseDelay = 0.3f;

    /** 구슬이 웅덩이 표면(발 높이)에서 BeamHeight까지 떠오르는 시간. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.01", Units = "s"))
    float OrbRiseTime = 0.8f;

    /** 발사 종료 시 구슬이 줄어드는 시간. 이후 웅덩이가 흐려진다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "0.0", Units = "s"))
    float OrbDespawnTime = 0.3f;


    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb")
    bool bRandomizeSpinDirection = true;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Orb", meta = (ClampMin = "-60.0", ClampMax = "60.0", Units = "deg"))
    float PinwheelAngleDegrees = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float WindupTime = 1.6f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float IgniteDelay = 0.15f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float ActionToLoopTime = 0.75f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float FireDuration = 6.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float BeamFadeOutTime = 0.3f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.55f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.01", ClampMax = "0.1", Units = "s"))
    float SimulationInterval = 0.0333f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation", meta = (ClampMin = "0.0", Units = "deg/s"))
    float WindupYawRate = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation", meta = (ClampMin = "0.0", Units = "deg/s"))
    float FireYawRate = 35.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation", meta = (ClampMin = "0.0", Units = "s"))
    float YawRampTime = 0.6f;

    /** 0이면 Fire 구간의 회전 반전을 사용하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation", meta = (ClampMin = "0.0", Units = "s"))
    float ReverseAtFireTime = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rotation", meta = (ClampMin = "0.0", Units = "s"))
    float ReverseBlendTime = 0.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam", meta = (ClampMin = "100.0", Units = "cm"))
    float BeamMaxLength = 1800.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam", meta = (ClampMin = "10.0", Units = "cm"))
    float BeamWidth = 70.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam")
    TArray<TEnumAsByte<EObjectTypeQuery>> BlockingObjectTypes = { UEngineTypes::ConvertToObjectType(ECC_WorldStatic) };

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Corrosion", meta = (ClampMin = "25.0", Units = "cm"))
    float CorrosionCellSize = 100.0f;

    /**
     * 같은 Cell을 서로 다른 레이저 통과로 몇 번 맞아야 관통하는지. 2 = 첫 레이저는 막고 두 번째 레이저에 관통.
     * 시간 누적 방식은 거리가 멀수록 레이저가 빨리 지나가 먼 벽이 거의 뚫리지 않아 통과 횟수 방식으로 바꿨다.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Corrosion", meta = (ClampMin = "1"))
    int32 PiercePassCount = 2;

    /** 같은 레이저가 같은 Cell을 다시 한 번의 통과로 셀 때까지의 최소 간격 (경계 떨림 방지). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Corrosion", meta = (ClampMin = "0.05", Units = "s"))
    float PierceRearmTime = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Corrosion", meta = (ClampMin = "10.0", Units = "cm"))
    float ExitProbeLength = 400.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Corrosion", meta = (ClampMin = "0", ClampMax = "5"))
    int32 MaxPiercesPerBeam = 3;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage")
    TSubclassOf<UGameplayEffect> DamageEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
    float BaseDamage = 0.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
    float AttackPowerScale = 0.6f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0", Units = "s"))
    float HitInterval = 0.5f;

    /** 피해 후보 Box의 Z 반높이이며 XY 피해 범위에는 영향을 주지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "100.0", Units = "cm"))
    float DamageBroadphaseHalfHeight = 5000.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Damage")
    EASImpactPreset ImpactPreset = EASImpactPreset::Standard;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Status")
    TSubclassOf<UGameplayEffect> OnHitStatusEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    FName WindupSection = TEXT("WindupStart");

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    FName ActionSection = TEXT("Action");

    /** 발사 유지 전용 Section을 추가하기 전까지 사용한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    FName FireLoopSection = TEXT("WindupLoop");

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    FName RecoverySection = TEXT("Recovery");

    /** 비워 두면 Native PoisonOrb Rig를 스폰한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TSubclassOf<AASBossSpiderPoisonOrbRig> RigClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TObjectPtr<UNiagaraSystem> OrbVFX = nullptr;

    /** 발사 직전 구슬의 Hot 색과 발광이 밝아지는 시간. 0이면 사용하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation", meta = (ClampMin = "0.0", Units = "s"))
    float OrbWindupHotTime = 0.3f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TObjectPtr<UNiagaraSystem> BeamVFX = nullptr;

    /**
     * 켜면 빔 길이 · 페이드를 매 프레임 User.BeamLength / User.BeamFade 파라미터로 넘기고 컴포넌트 스케일은 1로 둔다
     * (보스 전용 빔 NS_BossSpider_PoisonBeam용 — 길이가 달라도 물줄기 무늬 · 입자가 늘어나지 않는다).
     * 끄면 기존 방식: 최대 길이로 한 번 시작하고 컴포넌트 X 스케일로 길이를 맞춘다 (NS_VenomSpider_HighPressureJet용).
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    bool bBeamVFXReadsLengthEveryFrame = false;

    /** 발사 시작 시 빔이 구슬에서 최대 사거리까지 뻗어 나가는 시간 (표시만, 피해 판정은 그대로). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation", meta = (ClampMin = "0.0", Units = "s"))
    float BeamExtendTime = 0.12f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TObjectPtr<UNiagaraSystem> WallBurnVFX = nullptr;

    /** 빔이 실제 벽면에 처음 닿을 때 한 번 재생하는 독액 비산. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TObjectPtr<UNiagaraSystem> WallImpactVFX = nullptr;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
    TObjectPtr<UNiagaraSystem> PierceBurstVFX = nullptr;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal")
    TObjectPtr<UMaterialInterface> ScorchDecalMaterial = nullptr;

    /** 구슬 궤도와 독립적인 웅덩이의 표시 및 피해 반경. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle", meta = (ClampMin = "1.0", Units = "cm"))
    float PuddleRadius = 500.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle", meta = (ClampMin = "0.0", Units = "s"))
    float PuddleSpreadDuration = 0.24f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle", meta = (ClampMin = "0.0", Units = "s"))
    float PuddleFadeDuration = 0.65f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle")
    TObjectPtr<UMaterialInterface> PuddleMaterial = nullptr;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle")
    TSubclassOf<AASMonsterSlowFieldActor> PuddleFieldClass;

    /** 비우면 장판은 표현만 하고 둔화는 없다. 웅덩이 피해는 이 값과 상관없이 Ability가 준다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Puddle")
    TSubclassOf<UGameplayEffect> PuddleSlowEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal")
    TObjectPtr<UMaterialInterface> HoleDecalMaterial = nullptr;

    /**
     * 벽 자국(부식 줄 · 관통 구멍 줄)은 벽면마다 가로로 이어지는 데칼 줄이다.
     * 같은 벽면 · 같은 높이에 닿은 지점은 어느 레이저든 기존 줄을 늘려 합친다 (점처럼 따로 박히지 않음).
     * 무늬는 월드 좌표에 고정되어 줄끼리 겹치거나 이어져도 이음매가 보이지 않는다.
     * 부식 줄의 세로 반높이 (흘러내림 포함).
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1.0", Units = "cm"))
    float ScorchDecalHalfHeight = 30.0f;

    /** 부식 텍스처(가로로 이어지는 띠) 한 장이 벽에서 차지하는 길이. 텍스처 4:1 × 높이 60 cm = 240 cm. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1.0", Units = "cm"))
    float ScorchTileLength = 240.0f;

    /** 줄 양 끝이 자연스럽게 사라지는 길이. 줄 길이에 이만큼 더해 끝이 레이저 지점을 덮는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "0.0", Units = "cm"))
    float ScorchEndFade = 40.0f;

    /** 줄 하나의 최대 길이. 넘으면 새 줄을 시작한다 (긴 데칼이 모서리를 넘어 투영되는 것 방지). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "10.0", Units = "cm"))
    float ScorchMaxStrokeLength = 800.0f;

    /** 기존 줄 끝에서 벽을 따라 이 거리 안이면 그 줄을 늘린다. 더 멀면 새 줄을 시작한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1.0", Units = "cm"))
    float ScorchMaxGap = 120.0f;

    /** 같은 벽면 판정: 충돌 지점이 줄 평면에서 벗어나도 되는 거리. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "0.0", Units = "cm"))
    float ScorchPlaneTolerance = 15.0f;

    /** 같은 벽면 판정: 법선이 줄 법선과 벌어져도 되는 각도. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "0.0", ClampMax = "90.0", Units = "deg"))
    float ScorchNormalTolerance = 15.0f;

    /** 관통 구멍 줄의 세로 반높이. 입구 · 출구 벽면에 부식 줄과 같은 방식으로 이어 그린다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1.0", Units = "cm"))
    float HoleDecalHalfSize = 55.0f;

    /** 구멍 띠 텍스처 한 장이 벽에서 차지하는 길이. 텍스처 4:1 × 높이 110 cm = 440 cm. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1.0", Units = "cm"))
    float HoleTileLength = 440.0f;

    /** 구멍 줄 양 끝이 사라지는 길이. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "0.0", Units = "cm"))
    float HoleEndFade = 60.0f;

    /** 데칼 로컬 X축 반두께다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (Units = "cm"))
    float DecalDepth = 40.0f;


    /** 동시에 남아 있는 벽 자국 줄(부식 + 구멍) 최대 수. 한도에서는 기존 자국을 유지한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "1"))
    int32 MaxScorchDecals = 160;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (Units = "s"))
    float DecalLingerTime = 2.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (Units = "s"))
    float DecalFadeTime = 1.5f;

    /** 마지막 접촉 시각이 가장 오래된 자국과 가장 최근 자국의 페이드 시작 간격. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Decal", meta = (ClampMin = "0", Units = "s"))
    float DecalFadeStaggerTime = 1.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Telegraph")
    TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;
};

/** 보스 스파이더의 원형 거미줄 장판과 속박·탈출 규칙의 단일 원본이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderWebTrapConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    /** Tail Montage 재생 시작부터 거미줄을 위로 발사하는 프레임까지의 시간이다. Indicator 시간은 아니다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "0.0", Units = "s"))
    float CastWindupTime = 0.9f;

    /** 발사 시 잠근 위치에 거미줄이 도착하기까지의 시간이며 Indicator 지속시간과 같다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "0.05", Units = "s"))
    float ProjectileFlightTime = 0.9f;

    /** 발사 뒤 보스의 동작 후딜이다. 발사체 비행과 동시에 진행한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.25f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "1.0", Units = "cm"))
    float TrapRadius = 260.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "0.0", Units = "s"))
    float ArmTime = 0.9f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap", meta = (ClampMin = "0.1", Units = "s"))
    float Lifetime = 8.0f;

    /** 적용하는 WebBound GameplayEffect의 실제 지속시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Bound", meta = (ClampMin = "0.1", Units = "s"))
    float BoundDuration = 2.2f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Bound", meta = (ClampMin = "0.05", Units = "s"))
    float EscapeInputWindow = 2.0f;

    /** RPC 지연을 고려해 탈출 입력을 더 받는 서버 시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Bound", meta = (ClampMin = "0.0", Units = "s"))
    float EscapeInputGrace = 0.2f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Bound", meta = (ClampMin = "1"))
    int32 RequiredEscapeInputs = 5;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Spawn", meta = (ClampMin = "1", ClampMax = "3"))
    int32 MaxTrapCount = 3;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Bound")
    TSubclassOf<UGameplayEffect> WebBoundEffectClass;

    /** 복제 및 서버 Gameplay를 담당하는 Native Trap Actor 또는 그 BP Cosmetic 자식이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Spawn")
    TSubclassOf<AASBossSpiderWebTrap> TrapActorClass;

    /** 발사 시 잠근 각 위치에 비행 시간 동안 표시할 원형 Indicator다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Web Trap|Spawn")
    TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;
};

/** 보스 스파이더의 알 생성·부화·엘리트 소환 규칙의 단일 원본이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderEggSummonConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon", meta = (ClampMin = "0.0", Units = "s"))
    float CastWindupTime = 0.8f;

    /** Action Section 시작 뒤 꼬리 충격 Cue와 알 하강을 시작하기까지의 지연이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon", meta = (ClampMin = "0.0", Units = "s"))
    float ActionSpawnDelay = 0.133f;

    /** Action Section 전체 길이. 끝나면 Recovery Section으로 전환한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon", meta = (ClampMin = "0.0", Units = "s"))
    float ActionDuration = 0.533f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 0.8f;

    /** 한 명의 플레이어를 상대로 만드는 기본 알 수다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Count", meta = (ClampMin = "1", ClampMax = "6"))
    int32 BaseEggCount = 3;

    /** 두 번째 살아 있는 플레이어부터 한 명당 추가하는 알 수다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Count", meta = (ClampMin = "0", ClampMax = "6"))
    int32 AdditionalEggsPerAlivePlayer = 1;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Count", meta = (ClampMin = "1", ClampMax = "6"))
    int32 MaxEggCount = 6;

    /** 현재 타깃을 중심으로 한 알 생성 반경이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Placement", meta = (ClampMin = "0.0", Units = "cm"))
    float SpawnMinRadius = 350.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Placement", meta = (ClampMin = "0.0", Units = "cm"))
    float SpawnMaxRadius = 700.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Placement", meta = (ClampMin = "1.0", Units = "cm"))
    float MinEggSpacing = 260.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Hatch", meta = (ClampMin = "0.05", Units = "s"))
    float HatchDelay = 4.0f;

    /** 생성된 알이 천장에서 지면으로 내려오는 시간. 착지 전에는 피해를 받지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Hatch", meta = (ClampMin = "0.0", Units = "s"))
    float EggDescentDuration = 0.8f;

    /** 부화 VFX/SFX를 보여 준 뒤 Native Egg Actor를 제거하기까지의 시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Hatch", meta = (ClampMin = "0.0", Units = "s"))
    float HatchDespawnDelay = 0.5f;

    /** Gameplay 수명주기를 담당하는 Native Egg Actor 또는 그 BP Cosmetic 자식이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Spawn")
    TSubclassOf<AASBossSpiderEgg> EggActorClass;

    /** 부화 시 생성하는 엘리트 몬스터 BP/C++ 클래스다. 해당 몬스터의 Definition은 그 클래스가 소유한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Egg Summon|Spawn")
    TSubclassOf<AASMonsterCharacter> EliteMinionClass;
};

/** 보스 스파이더의 상승·추적·착지·Shockwave 규칙의 단일 원본이다. */
USTRUCT(BlueprintType)
struct FASBossSpiderCeilingSlamConfig : public FASMonsterPatternRuntimeConfig
{
    GENERATED_BODY()

    /** Rise Montage 시작 뒤 실제 Actor 상승 이동을 시작하기까지의 지연이다. Tail 0~40f와 Rise 이륙 예비동작을 포함한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float RiseMovementStartDelay = 1.65f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float WebAttachLeadTime = 0.25f;

    /** Rise 애니메이션의 이륙 프레임부터 마지막 자세까지 Actor root가 상승하는 시간이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.05", Units = "s"))
    float RiseDuration = 0.67f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float TargetTrackingDuration = 1.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.05", Units = "s"))
    float LandingTelegraphDuration = 0.9f;

    /** 착지 순간부터 Land+Recovery Montage가 끝날 때까지의 전체 시간이다. Shockwave 진행과 동시에 계산한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Timing", meta = (ClampMin = "0.0", Units = "s"))
    float RecoveryTime = 1.8f;

    /** 상승 중 보스 Actor root가 실제로 이동하는 높이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Movement", meta = (ClampMin = "0.0", Units = "cm"))
    float RiseHeight = 1800.0f;

    /** 착지 시 보스와 플레이어 Capsule 반경 합에 추가하는 Native 충돌 분리 여유다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Movement", meta = (ClampMin = "0.0", Units = "cm"))
    float LandingCapsuleClearance = 30.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Impact", meta = (ClampMin = "1.0", Units = "cm"))
    float LandingRadius = 600.0f;

    /** 착지 판정 범위 밖으로 플레이어 캡슐을 보낸 뒤 남길 수평 여유 거리다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Knockback", meta = (ClampMin = "1.0", Units = "cm"))
    float LandingKnockbackClearance = 30.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Knockback", meta = (ClampMin = "1.0", Units = "cm"))
    float LandingKnockbackHeight = 60.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Knockback", meta = (ClampMin = "0.05", Units = "s"))
    float LandingKnockbackDuration = 0.35f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Impact", meta = (ClampMin = "0.0"))
    float LandingBaseDamage = 30.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Impact", meta = (ClampMin = "0.0"))
    float LandingAttackPowerScale = 1.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Shockwave", meta = (ClampMin = "0", ClampMax = "3"))
    int32 ShockwaveCount = 3;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Shockwave", meta = (ClampMin = "0.0", Units = "s"))
    float ShockwaveInterval = 0.25f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Shockwave", meta = (ClampMin = "1.0", Units = "cm"))
    float ShockwaveRadius = 850.0f;

    /** 착지 피해 대비 Shockwave 한 번의 피해 비율이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Shockwave", meta = (ClampMin = "0.0"))
    float ShockwaveDamageMultiplier = 0.5f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Impact")
    EASImpactPreset ImpactPreset = EASImpactPreset::Heavy;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Effects")
    TSubclassOf<UGameplayEffect> DamageEffectClass;

    /** 착지 직격에만 적용하는 상태효과다. Shockwave에는 중복 적용하지 않는다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Effects")
    TSubclassOf<UGameplayEffect> OnLandingStatusEffectClass;

    /** 상승부터 착지까지 보스 자신에게 적용하는 Untargetable 효과다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Effects")
    TSubclassOf<UGameplayEffect> CeilingUntargetableEffectClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Telegraph")
    TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Presentation")
    TSubclassOf<AASBossSpiderCeilingWebTether> CeilingWebTetherClass;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ceiling Slam|Presentation")
    TSubclassOf<AASBossSpiderStoneRupture> StoneRuptureClass;
};

/**
 * 보스 스파이더 PatternSet의 타입 검증용 자식이다.
 * 실제 수치와 구성은 PatternEntries 및 이 Asset의 보스 공통 Runtime 설정에만 저장한다.
 */
UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASBossSpiderPatternSet : public UASMonsterPatternSet
{
    GENERATED_BODY()

public:
    UASBossSpiderPatternSet();

    /** Pattern이 아닌 보스 본체 충돌 보정의 단일 데이터 원본이다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Overlap Resolution")
    FASBossSpiderOverlapResolutionConfig OverlapResolution;

#if WITH_EDITOR
    virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
