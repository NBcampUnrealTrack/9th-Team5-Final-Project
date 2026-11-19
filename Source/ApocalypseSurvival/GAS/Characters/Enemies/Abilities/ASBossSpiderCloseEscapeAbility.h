#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ASBossSpiderCloseEscapeAbility.generated.h"

class AASMonsterCharacter;
class AASMonsterAttackIndicatorActor;
class UAbilityTask_WaitGameplayEvent;

/**
 * 초근접 압박을 끊기 위한 보스 스파이더 전용 커밋형 후방 도약이다.
 * AI MoveTo가 아니라 서버 RootMotionSource로 정해진 시간과 거리만 이동한다.
 */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderCloseEscapeAbility : public UASMonsterComboStepAbility
{
	GENERATED_BODY()

public:
	UASBossSpiderCloseEscapeAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Close Escape|Cosmetic")
	void OnCloseEscapeStarted();

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Close Escape|Cosmetic")
	void OnCloseEscapeMovementStarted();

	UFUNCTION(BlueprintImplementableEvent, Category = "Boss Spider|Close Escape|Cosmetic")
	void OnCloseEscapeFinished(bool bWasCancelled);

private:
	bool ResolveCloseEscapeConfig(FASBossSpiderCloseEscapeConfig& OutConfig) const;
	AActor* ResolveEscapeTarget() const;
	bool ResolveSafeTravel(AASMonsterCharacter& Monster, const AActor& Target);
	bool StartCommittedMovement(AASMonsterCharacter& Monster);
	void ApplyLockedFacing();
	void BeginRecovery();
	void TryStartLandingCounter();
	void ClearCounterIndicator();

	UFUNCTION()
	void HandleCounterHit(FGameplayEventData Payload);

	void FinishEscape();
	void CancelEscape();
	void CleanupEscape(bool bWasCancelled);
	void StopAIMovement();
	void RestoreAIFacing();
	void RestoreCharacterMovement();

	FASBossSpiderCloseEscapeConfig ActiveConfig;
	TWeakObjectPtr<AActor> EscapeTarget;
	FVector LockedFacing = FVector::ForwardVector;
	FVector EscapeDirection = -FVector::ForwardVector;
	float ResolvedTravelDistance = 0.0f;
	TOptional<uint16> ActiveRootMotionSourceId;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> CounterIndicator;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitGameplayEvent> CounterHitEventTask;

	double CounterLandingDeadline = 0.0;

	FTimerHandle MovementTimerHandle;
	FTimerHandle RecoveryTimerHandle;
	FTimerHandle FacingTimerHandle;
	TEnumAsByte<EMovementMode> PreviousMovementMode = MOVE_Walking;
	uint8 PreviousCustomMovementMode = 0;
	bool bMovementModeChanged = false;
	bool bHasActiveConfig = false;
	bool bCleanupComplete = true;
};
