#pragma once

#include "Characters/Enemy/Data/ASZombieBrutePatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ASZombieBruteGrabAbility.generated.h"

class AASPlayerCharacter;
class AASZombieBruteCharacter;
struct FOnAttributeChangeData;

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASZombieBruteGrabAbility : public UASHumanoidBossPatternAbility
{
	GENERATED_BODY()

public:
	UASZombieBruteGrabAbility();

	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const override;
	virtual void StartWindupPresentation() override;
	virtual bool ExecuteTelegraphedPattern() override;
	virtual void EndPattern(bool bWasCancelled) override;

private:
	bool ResolveConfig();
	void PlayTimedMontage(UAnimMontage* Montage, float Duration);
	void TickCharge();
	FVector GetChargeGrabHalfExtent() const;
	bool IsChargeBlockingSurface(const FHitResult& Hit) const;
	bool FindBlockingWall(const FVector& Start, const FVector& End, FHitResult& OutHit) const;
	bool IsChargeGrabObstructed(const FVector& GrabOrigin, const AASPlayerCharacter& Player) const;
	FVector FollowChargeFloor(const FVector& End) const;
	void StartMissRecovery();
	void FinishRecovery();

	bool BeginHold(AASPlayerCharacter& Player);
	void StartLift();
	void PlayHoldMontage();
	void ScheduleHoldTick();
	void TickHold();
	void UnbindHoldEvents(AASPlayerCharacter* Player);
	AASPlayerCharacter* ClearHold(const TCHAR* Reason);
	void ReleaseHeldPlayer(const TCHAR* Reason);
	void OnBruteHealthChanged(const FOnAttributeChangeData& Data);
	void OnHoldInterrupted(FGameplayTag Tag, int32 TagCount);
	void BeginSlamWindup();
	void BeginSlamDescent();
	void TickSlamDescent();
	void SlamHeldPlayer();
	void ThrowHeldPlayer();
	FVector ChooseThrowDirection() const;
	FGameplayEffectSpecHandle MakeDamageSpec(float Damage) const;

	UPROPERTY(Transient)
	FASZombieBruteGrabConfig ActiveConfig;

	TWeakObjectPtr<AASZombieBruteCharacter> Brute;
	TWeakObjectPtr<AASPlayerCharacter> HeldPlayer;
	FVector LockedDirection = FVector::ForwardVector;
	double LastChargeStepTime = 0.0;
	double HoldStartTime = 0.0;
	double HoldDeadline = 0.0;
	double NextHoldDamageTime = 0.0;
	double SlamDescentStart = 0.0;
	float DistanceTraveled = 0.0f;
	float RescueDamage = 0.0f;
	TOptional<EMovementMode> SavedMovementMode;
	uint8 SavedCustomMovementMode = 0;
	TOptional<EVisibilityBasedAnimTickOption> SavedMeshTickOption;

	FDelegateHandle BruteHealthHandle;
	FDelegateHandle BruteStunHandle;
	FDelegateHandle PlayerDeathHandle;
	FDelegateHandle PlayerDownedHandle;

	FTimerHandle ChargeTimer;
	FTimerHandle HoldTimer;
	FTimerHandle GrabMontageTimer;
	FTimerHandle RecoveryTimer;
};
