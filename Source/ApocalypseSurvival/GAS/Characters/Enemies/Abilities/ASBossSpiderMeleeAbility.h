#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ASBossSpiderMeleeAbility.generated.h"

class AASMonsterCharacter;
class UAbilityTask_WaitGameplayEvent;

/**
 * 보스 스파이더의 회피 가능한 근접 평타다.
 * 선딜 초반에만 타깃을 추적하고, 방향 고정 뒤 AnimNotify 타격 프레임에 고정 Cone을 판정한다.
 */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderMeleeAbility : public UASMonsterComboStepAbility
{
	GENERATED_BODY()

public:
	UASBossSpiderMeleeAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

protected:
	/** 얇은 GA Blueprint Shell이 지정한 Montage의 선택적 시작 Section이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Basic Melee|Presentation")
	FName MontageStartSection = NAME_None;

	/** Hit Notify보다 몇 초 먼저 지속 Trail Cue를 시작할지 결정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Basic Melee|Presentation",
		meta = (ClampMin = "0.0", Units = "s"))
	float TrailLeadTime = 0.08f;

	/** Trail Cue를 유지하는 시간이다. Ability 취소 시에는 즉시 제거한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Basic Melee|Presentation",
		meta = (ClampMin = "0.0", Units = "s"))
	float TrailDuration = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Basic Melee|Presentation",
		meta = (Categories = "GameplayCue.BossSpider.Melee"))
	FGameplayTag TrailCueTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Basic Melee|Presentation",
		meta = (Categories = "GameplayCue.BossSpider.Melee"))
	FGameplayTag ImpactCueTag;

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeStarted();

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeFacingLocked();

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeAttackFrame();

	/** 실제 피해 적용에 성공한 Actor마다 호출한다. Miss에서는 호출하지 않는다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeConfirmedHit(AActor* HitActor, FVector HitLocation);

	/** 기존 GA Blueprint 호환용이다. 실제 Actor 적중이 하나 이상일 때만 한 번 호출한다. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeHit();

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Basic Melee|Cosmetic")
	void OnBasicMeleeFinished(bool bWasCancelled);

private:
	bool ResolveMeleeConfig(FASBossSpiderMeleeConfig& OutConfig, FASMonsterPatternEntry& OutPattern) const;
	bool ResolveHitNotifyDelay(float PlayRate, float& OutHitNotifyDelay) const;
	bool IsTargetInActivationRange(const AASMonsterCharacter& Monster, const AActor& Target,
		const FASMonsterPatternEntry& Pattern) const;
	void UpdateTrackingFacing();
	void LockFacing();
	void StartMeleeTrailPresentation();
	void StopMeleeTrailPresentation();
	void ExecuteMeleeImpactPresentation(AActor& HitActor);

	UFUNCTION()
	void HandleMeleeHitEvent(FGameplayEventData Payload);

	void HandleHitTimeout();
	TArray<AActor*> ApplyMeleeHit();
	void BeginRecovery();
	void FinishMelee();
	void CancelMelee();
	void CleanupMelee(bool bWasCancelled);
	void StopAIMovement();
	void RestoreAIFacing();
	FGameplayEffectSpecHandle MakeConfiguredDamageSpec() const;

	FASBossSpiderMeleeConfig ActiveConfig;
	TWeakObjectPtr<AActor> LockedTarget;
	FVector LockedFacing = FVector::ForwardVector;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitGameplayEvent> HitEventTask;

	FTimerHandle FacingUpdateTimerHandle;
	FTimerHandle FacingLockTimerHandle;
	FTimerHandle TrailStartTimerHandle;
	FTimerHandle TrailStopTimerHandle;
	FTimerHandle HitTimeoutTimerHandle;
	FTimerHandle RecoveryTimerHandle;
	double FacingLockedWorldTime = 0.0;
	float ResolvedHitNotifyDelay = 0.0f;
	bool bHasActiveConfig = false;
	bool bFacingLocked = false;
	bool bHitApplied = false;
	bool bCleanupComplete = true;
};

