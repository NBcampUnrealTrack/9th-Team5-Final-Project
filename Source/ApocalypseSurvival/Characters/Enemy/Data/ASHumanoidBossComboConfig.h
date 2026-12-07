#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASHumanoidBossPatternSet.h"
#include "ASHumanoidBossComboConfig.generated.h"

class UAnimMontage;
class UCurveVector;

UENUM(BlueprintType)
enum class EASHumanoidBossComboMode : uint8 { Attacks, Guard, Dodge };

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossComboStep
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> Montage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> EnragedMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Duration = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Windup = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnragedWindup = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnragedDuration = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SecondHitDelay = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RecoveryTimeScale = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WindupTimeScale = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius = 450.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Angle = 100.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Damage = 20.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BoxLength = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BoxWidth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnragedBoxLength = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnragedBoxWidth = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EnragedDamageMultiplier = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TravelDistance = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LaunchHeight = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bMovingDamage = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bMoveUntilHit = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bRequirePreviousHit = false;
	/** 0보다 크면 공격 방향으로 적중한 플레이어를 넉백한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HitKnockbackDistance = 0.0f;
	/** 0보다 크면 적중한 플레이어를 해당 시간 동안 그로기 상태로 만든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HitGroggyDuration = 0.0f;
	/** 적중한 플레이어의 그로기 상태를 즉시 해제한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bReleaseGroggyOnHit = false;
	/** 적중한 경우 다음 몽타주를 현재 몽타주의 블렌드 아웃에 겹쳐 시작한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bChainWithoutIdle = false;
	/** bChainWithoutIdle 적중 시, 타격 후 이 시간(초)이 지나면 남은 후딜을 건너뛰고 다음 단계로 넘어간다. 0이면 몽타주 끝까지 기다린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0.0")) float ChainDelayAfterHit = 0.0f;
	/** 이동하며 두 번 타격하는 단계에서, 이동을 2타 판정 시점에 끝내 후딜 동안 미끄러지지 않게 한다. TravelDistance는 1타~2타 사이에 이동한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bStopMoveAtSecondHit = false;
	/** bChainWithoutIdle 단계가 빗나가도 다음 단계로 이어 붙인다. 꺼져 있으면 적중했을 때만 이어진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bChainOnMiss = false;
	/** 이 단계를 시작할 때 대상 방향으로 몸을 다시 돌려 시전한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bAimAtTargetOnStart = false;
	bool IsValid() const;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossComboConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EASHumanoidBossComboMode Mode = EASHumanoidBossComboMode::Attacks;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) uint8 RequiredPhase = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bEnragedOnly = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSubclassOf<UGameplayEffect> DamageEffectClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FASHumanoidBossComboStep> Steps;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> GuardBegin;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> GuardEnd;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> GuardBreak;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> StunLoop;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> StunEnd;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> GuardHit;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> JumpBegin;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> JumpLoop;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardDuration = 6.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardReduction = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardBreakHealthFraction = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StunDuration = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardWalkSpeedMultiplier = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardJogSpeedMultiplier = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardJogEnterDistance = 1000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardJogExitDistance = 750.0f;
	/** While guarding the boss keeps the target between these distances: closer backs off, farther approaches, inside circles. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardKeepMinDistance = 550.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardKeepMaxDistance = 900.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardFlinchHealthFraction = 0.025f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GuardFlinchCooldown = 1.0f;
	/** 가드가 끝난 뒤 낙하 공격(점프) 대신 돌진 패턴으로 이어 간다. 기본 꺼짐이라 기존 동작과 같다. 가드 모드에서만 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard|Follow Up") bool bChargeAfterGuard = false;
	/** 가드 뒤 돌진의 선딜(Windup Time) 배율. 0.5면 기존 선딜의 절반이다. 나머지 돌진 수치는 그대로다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard|Follow Up", meta = (ClampMin = "0.05", ClampMax = "1.0", EditCondition = "bChargeAfterGuard")) float ChargeWindupScale = 0.5f;
	/** 가드가 끝난 뒤 돌진을 우선 선택하는 시간(초). 이 안에 돌진을 못 쓰면(쿨타임·거리) 연계는 사라지고 다른 패턴으로 넘어간다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard|Follow Up", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bChargeAfterGuard")) float ChargeFollowUpWindow = 3.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float JumpDuration = 1.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float JumpTrackFraction = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float JumpMaxDistance = 1200.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UCurveVector> JumpPathCurve;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TObjectPtr<UAnimMontage>> DodgeMontages;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DodgeDistance = 260.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DodgeDuration = 0.45f;
	bool IsValid() const;
};
