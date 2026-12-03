#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffectTypes.h"
#include "ASBossSpiderCeilingSlamAbility.generated.h"

class AASMonsterAttackIndicatorActor;
class AASMonsterCharacter;
class AASBossSpiderCeilingWebTether;

/** 상승·추적·위치 확정·착지·Shockwave를 서버 C++로 실행하는 보스 스파이더 특수 패턴이다. */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderCeilingSlamAbility : public UASMonsterComboStepAbility
{
    GENERATED_BODY()

public:
	UASBossSpiderCeilingSlamAbility();

    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicatedEndAbility, bool bWasCancelled) override;

protected:
	/** Combo Core asset uses this to finish immediately after the common landing impact. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Ceiling Slam|Combo")
	bool bFinishAfterLanding = false;

    virtual void StartWindupPresentation() override;
    virtual void StartActionPresentation() override;

    /** Tail 예비동작과 Rise를 한 번 재생하고, 자산의 Auto Blend Out 비활성화로 공중 마지막 자세를 유지한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Ceiling Slam|Presentation")
    FASMonsterPresentationMontage RisePresentationMontage;

    /** 착지 순간 Land와 Recovery를 연속 재생한다. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Ceiling Slam|Presentation")
    FASMonsterPresentationMontage LandingPresentationMontage;

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamRiseStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamTrackingStarted();

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamLandingTelegraph(const FVector& LockedLocation);

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamLanded(const FVector& LandingLocation);

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamShockwave(int32 ShockwaveIndex, const FVector& Origin, float Radius);

    UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Ceiling Slam|Cosmetic")
    void OnCeilingSlamFinished(bool bWasCancelled);

private:
    bool ResolveCeilingSlamConfig(FASBossSpiderCeilingSlamConfig& OutConfig, FASMonsterPatternEntry& OutPattern) const;
    bool IsTargetInActivationRange(const AASMonsterCharacter& Monster, const AActor& Target,
        const FASMonsterPatternEntry& Pattern) const;
    void BeginRise();
    void AttachRiseWeb();
    void BeginRiseMovement();
    void UpdateRise();
    void BeginTracking();
    void UpdateTracking();
    void BeginLandingTelegraph();
    void LandAndApplyImpact();
    void BeginNextShockwave();
    void BeginRecovery();
    void CompleteRecovery();
    void TryFinishCeilingSlam();
    void FinishCeilingSlam();
    void CancelCeilingSlam();
    void CleanupCeilingSlam(bool bWasCancelled);
    FVector ResolveGroundLocation(const FVector& CandidateLocation) const;
    void ApplyLandingKnockback(const AASMonsterCharacter& Monster, TConstArrayView<AActor*> HitActors);
    /** 플레이어 이격 뒤 보스 캡슐이 들어갈 수 있는 실제 착지 지면을 구한다. */
    TOptional<FVector> ResolvePhysicalLandingGround(const FVector& ImpactLocation) const;
    /** 추적 Indicator는 위치만 표시하고, 확정 뒤 Telegraph Indicator만 진행률 Fill을 사용한다. */
    void SpawnIndicator(float Duration, bool bUseVisualProgress);
    void DestroyIndicator();
    TArray<AActor*> ApplyRadialDamage(const FVector& Origin, float Radius, float DamageMultiplier, bool bApplyStatus);
    FGameplayEffectSpecHandle MakeConfiguredDamageSpec(float DamageMultiplier) const;
    FGameplayEffectSpecHandle MakeConfiguredLandingStatusSpec() const;
    void ApplyCeilingUntargetableEffect();
    void RemoveCeilingUntargetableEffect();
    void DisableElevatedMeshShadow();
    void RestoreElevatedMeshShadow();
    void SpawnCeilingWebTether();
    void DestroyCeilingWebTether();
    void StopAIMovement();
    void RestoreAIFacing();
    void RestoreCharacterMovement();
	FGameplayEventData MakeLandingCompletionPayload() const;

    FASBossSpiderCeilingSlamConfig ActiveConfig;
    FASMonsterPatternEntry ActivePattern;
    TWeakObjectPtr<AActor> LockedTarget;
    TWeakObjectPtr<AASMonsterAttackIndicatorActor> ActiveIndicator;
    TWeakObjectPtr<AASBossSpiderCeilingWebTether> ActiveWebTether;
    FVector RiseOrigin = FVector::ZeroVector;
    FVector LockedLandingLocation = FVector::ZeroVector;
    FVector ActualLandingGroundLocation = FVector::ZeroVector;
    FVector LockedFacing = FVector::ForwardVector;
    double PhaseStartTime = 0.0;
    FTimerHandle RiseStartTimerHandle;
    FTimerHandle WebAttachTimerHandle;
    FTimerHandle RiseTimerHandle;
    FTimerHandle TrackingTimerHandle;
    FTimerHandle LandingTimerHandle;
    FTimerHandle ShockwaveTimerHandle;
    FTimerHandle RecoveryTimerHandle;
    TEnumAsByte<EMovementMode> PreviousMovementMode = MOVE_Walking;
    uint8 PreviousCustomMovementMode = 0;
    FActiveGameplayEffectHandle CeilingUntargetableEffectHandle;
    int32 NextShockwaveIndex = 0;
    bool bHasActiveConfig = false;
    bool bMovementModeChanged = false;
    bool bIsElevated = false;
    bool bHasLanded = false;
    bool bShockwavesComplete = false;
    bool bRecoveryComplete = false;
    bool bPreviousMeshCastShadow = true;
    bool bMeshShadowStateCaptured = false;
    bool bCleanupComplete = true;
};
