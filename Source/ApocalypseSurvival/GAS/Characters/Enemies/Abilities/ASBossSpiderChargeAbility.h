#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterChargeAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ASBossSpiderChargeAbility.generated.h"

class AASMonsterAttackIndicatorActor;
class AASMonsterCharacter;
class UActorComponent;

/**
 * 보스 스파이더의 서버 권한 돌진.
 * 이동, 충돌, 피해, 인디케이터 수명과 정리는 모두 C++가 소유한다.
 * Blueprint 자식은 사운드·VFX·Montage와 Indicator Visual Class만 제공한다.
 */
UCLASS(Blueprintable, Config = Game, DefaultConfig)
class APOCALYPSESURVIVAL_API UASBossSpiderChargeAbility : public UASMonsterChargeAbility
{
    GENERATED_BODY()

public:
    UASBossSpiderChargeAbility();

    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData) override;

    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicatedEndAbility, bool bWasCancelled) override;

	/** The charge keeps its own windup timer instead of the pattern base timer. */
	virtual bool IsInPatternWindup() const override;

protected:
	/** Optional follow-up hooks; the Spider and CaptureCharge retain their default recovery. */
	virtual void OnChargeContact(AActor* Target) {}
	virtual float GetChargeRecoveryDuration() const;
	virtual void ApplyLockedFacing();
	float GetResolvedChargeDistance() const { return ResolvedTravelDistance; }
	/** 이번 돌진이 출발 검사나 이동 중 벽 검사로 막혔는지. */
	bool IsChargeBlockedByWall() const { return bBlockedByWall; }
	/** 이동 단계를 직접 처리하는 자식(인간형 보스)이 내비메시 끝에서 멈출 때 쓴다: 바로 앞에 벽이 있을 때만 벽에 막힌 돌진이다. */
	void SetChargeBlockedByWall(bool bBlocked) { bBlockedByWall = bBlocked; }
	bool IsBeyondBlockedCharge(const FVector& Point) const;
	void BeginRecovery();
	virtual void ApplyChargeDamage(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster);
	virtual bool MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& End);
	bool FindChargeBlocker(const AASMonsterCharacter& Monster, const FVector& Start,
		const FVector& End, FHitResult& OutHit) const;
	virtual bool FindWorldWall(const AASMonsterCharacter& Monster, const FVector& Start,
		const FVector& End, FHitResult& OutHit) const;
    /** CaptureCharge는 CombatComponent가 이번 Pattern 요청에 실어 준 WebBound 타깃을 반환하도록 재정의한다. */
    virtual AActor* ResolveChargeTarget() const;

    /** Activate 전과 Windup 종료 시점에 타깃의 패턴별 전제 조건을 검증한다. */
    virtual bool IsChargeTargetValid(const AActor* Target) const;

    /** 일반 Charge와 CaptureCharge가 충돌 연출 Cue를 서로 다르게 실행할 수 있게 한다. */
    virtual void ExecuteChargeImpactPresentation(const FGameplayCueParameters& CueParameters);

    /** Footstep dust and stop Cues. Other bosses reusing this executor replace the Spider tags; an empty tag plays nothing. */
    virtual FGameplayTag GetChargeMoveCueTag() const;

    /** 예고 목소리 소리 태그. 포획 돌진은 일반 돌진과 다른 경고 포효를 쓴다. */
    virtual FGameplayTag GetWindupAudioTag() const;
    virtual FGameplayTag GetChargeStopCueTag() const;

    /** 현재 AbilitySpec의 PatternId로 PatternSet RuntimeConfig를 찾아 실행 중 쓸 스냅샷을 만든다. */
    virtual bool ResolveChargeConfig(FASBossSpiderChargeConfig& OutConfig) const;

    virtual void StartWindupPresentation() override;
    virtual void StartActionPresentation() override;
    virtual void StartRecoveryPresentation() override;

private:
    void BeginChargeMovement();
    void StartChargeMovement();
    void TickChargeMovement();
    void FinishCharge();
    void CancelCharge();
    void CleanupCharge(bool bWasCancelled);

    void RestoreAIFacing();
    void StopAIMovement();
    void RestoreCharacterMovement();
    void SuspendOverlapGuard(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster);
    void RestoreOverlapGuard();
    void ResolveChargeTerrainOverlap(AASMonsterCharacter& Monster) const;
    void ResolveEndOverlap(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster);

    bool ResolveTravelDistance(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster,
        AActor& Target);
    bool ApplyInitialBlockerSweep(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster);
    FVector ProjectChargeLocationToGround(const FVector& CandidateLocation,
        const FASBossSpiderChargeConfig& Config, const AASMonsterCharacter& Monster) const;
    void EmitChargeFootstepDust(const FASBossSpiderChargeConfig& Config,
        const AASMonsterCharacter& Monster, float DistanceAlongPath, float LateralSign);

    void SpawnChargeIndicator(const FASBossSpiderChargeConfig& Config, AASMonsterCharacter& Monster);
    void DestroyChargeIndicator();
    FGameplayEffectSpecHandle MakeConfiguredDamageSpec(const FASBossSpiderChargeConfig& Config) const;
    FGameplayEffectSpecHandle MakeConfiguredStatusSpec(const FASBossSpiderChargeConfig& Config) const;

    TWeakObjectPtr<AActor> LockedTarget;
    FASBossSpiderChargeConfig ActiveConfig;
    bool bHasActiveConfig = false;
    FVector ChargeStartLocation = FVector::ZeroVector;
    FVector LastClearChargeLocation = FVector::ZeroVector;
    FVector LockedChargeDirection = FVector::ForwardVector;
    float ResolvedTravelDistance = 0.0f;
    float NextChargeDustDistance = 0.0f;
    bool bNextChargeDustRight = false;

    FASCombatTargetHitSet HitTargets;
    TWeakObjectPtr<AASMonsterAttackIndicatorActor> ActiveIndicator;

    FTimerHandle WindupTimerHandle;
    FTimerHandle MovementStartDelayTimerHandle;
    FTimerHandle MovementTimerHandle;
    FTimerHandle MovementTimeoutTimerHandle;
    FTimerHandle RecoveryTimerHandle;
    FTimerHandle FacingTimerHandle;

    TEnumAsByte<EMovementMode> PreviousMovementMode = MOVE_Walking;
    uint8 PreviousCustomMovementMode = 0;
    bool bMovementModeChanged = false;
    bool bRecoveryStarted = false;
    bool bBlockedByWall = false;
    bool bCleanupComplete = true;
    TWeakObjectPtr<UActorComponent> SuspendedOverlapGuard;
    bool bOverlapGuardTickWasEnabled = false;

protected:
    /** Default cue tags for the shared charge. Preload reads these from the same Ability class defaults. */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Boss Spider|Charge|Presentation|Cues", meta = (Categories = "GameplayCue"))
    FGameplayTag ChargeMoveCueTag;

    UPROPERTY(Config, EditDefaultsOnly, Category = "Boss Spider|Charge|Presentation|Cues", meta = (Categories = "GameplayCue"))
    FGameplayTag ChargeStopCueTag;

    UPROPERTY(Config, EditDefaultsOnly, Category = "Boss Spider|Charge|Presentation|Cues", meta = (Categories = "GameplayCue"))
    FGameplayTag ChargeImpactCueTag;

    /** Indicator가 차는 동안 WindupStart와 WindupLoop를 재생한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation")
    FASMonsterPresentationMontage WindupPresentationMontage;

    /** Indicator 완료 시 Launch로 시작하고, Montage 자산에서 Run Segment의 배율과 Loop를 구성한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation")
    FASMonsterPresentationMontage ActionPresentationMontage;

    /** 실제 C++ 이동이 끝난 뒤 급정지 Recovery를 재생한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation")
    FASMonsterPresentationMontage RecoveryPresentationMontage;

    /** 돌진 경로에 남기는 발구름 먼지 사이의 이동 거리(cm). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation|Dust",
        meta = (ClampMin = "25.0"))
    float ChargeDustStepSpacing = 160.0f;

    /** 중심선에서 좌우 발구름 먼지까지의 거리(cm). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation|Dust",
        meta = (ClampMin = "0.0"))
    float ChargeDustLateralOffset = 105.0f;

    /** 현재 몸체 중심보다 뒤쪽에 발구름 먼지를 놓는 거리(cm). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Charge|Presentation|Dust",
        meta = (ClampMin = "0.0"))
    float ChargeDustRearOffset = 65.0f;

    /** GA Blueprint Shell은 Cosmetic 작업만 수행한다. 반환값이나 Timer 흐름에는 관여하지 않는다. */
    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Charge|Cosmetic")
    void OnChargeWindupStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Charge|Cosmetic")
    void OnChargeMovementStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Charge|Cosmetic")
    void OnChargeRecoveryStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Charge|Cosmetic")
    void OnChargeFinished(bool bWasCancelled);
};
