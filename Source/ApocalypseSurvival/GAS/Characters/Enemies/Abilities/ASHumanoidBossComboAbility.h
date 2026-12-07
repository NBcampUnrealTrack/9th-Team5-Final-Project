#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASHumanoidBossComboConfig.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "GameplayEffect.h"
#include "ASHumanoidBossComboAbility.generated.h"

struct FOnAttributeChangeData;

namespace ASHumanoidBossTags
{
	APOCALYPSESURVIVAL_API FGameplayTag GetSpecialPatternTag(FName Name);
}

UCLASS()
class APOCALYPSESURVIVAL_API UASHumanoidBossGuardEffect : public UGameplayEffect
{
	GENERATED_BODY()
public: UASHumanoidBossGuardEffect();
};

UCLASS()
class APOCALYPSESURVIVAL_API UASHumanoidBossGuardSpeedEffect : public UGameplayEffect
{
	GENERATED_BODY()
public: UASHumanoidBossGuardSpeedEffect();
};

/** Shared staged executor for the selected giant patterns. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossComboAbility : public UASHumanoidBossPatternAbility
{
	GENERATED_BODY()
public:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
protected:
	virtual bool NeedsInitialDamageTelegraph() const override;
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& Out) const override;
	virtual void StartWindupPresentation() override;
	virtual bool ExecuteTelegraphedPattern() override;
	virtual void EndPattern(bool bCancelled) override;
private:
	friend class FASHumanoidBossComboTest;
	enum class EExecution : uint8 { Steps, Guard, GuardRelease, Break, Stun, StunEnd, Jump, Dodge };
	bool ResolveConfig();
	bool StartStep(int32 Index, bool bFirst = false);
	void TickExecution();
	void HitStep();
	void HitSecondPulse();
	void ApplyHit(const FVector& Start, const FVector& End, bool bMoving);
	bool StartMove(const FVector& Direction, float Distance, float Duration);
	void StopMove();
	void StartGuard();
	void RemoveGuard();
	void OnGuardDamage(const FOnAttributeChangeData& Data);
	void StartJump();
	void TickJump(float Elapsed);
	bool ResolveLanding(FVector& Out) const;
	void SetGuardSpeed(bool bJog);
	void UpdateGuardSpacing(class AASMonsterCharacter* Monster);
	/** Where guard movement heads: toward the keep band when outside it, otherwise a short arc around the target. */
	FVector GetGuardDestination(const FVector& BossLocation, const FVector& TargetLocation, int32 Side) const;
	float Now() const;
	UPROPERTY(Transient) FASHumanoidBossComboConfig Config;
	UPROPERTY(Transient) FASHumanoidBossComboStep Step;
	TWeakObjectPtr<AActor> Target;
	FVector Facing = FVector::ForwardVector;
	FVector LockedStepOrigin = FVector::ZeroVector;
	FVector PreviousLocation = FVector::ZeroVector;
	FVector LockedLanding = FVector::ZeroVector;
	TSet<TWeakObjectPtr<AActor>> HitActors;
	EExecution Execution = EExecution::Steps;
	int32 StepIndex = 0;
	int32 StrafeSide = 1;
	float NextStrafeFlip = 0;
	float WindupScale = 1, OriginalStepDuration = 1, StepDamageScale = 1;
	float StartTime = 0, LastPursuit = 0, GuardDamage = 0, NextFlinch = 0, ResumePursuit = 0;
	/** 가드 중 유지할 목표 거리. 유지 최소~최대 사이에서 무작위로 뽑고 주기적으로 다시 뽑는다. */
	float GuardKeepGoal = 0;
	bool bStepHit = false, bPreviousHit = false, bJogging = false, bJumpLoop = false, bLandingLocked = false, bInitialEffectStarted = false;
	FTimerHandle ExecutionTimer, SecondHitTimer;
	FDelegateHandle DamageDelegate;
	FActiveGameplayEffectHandle GuardEffect, GuardSpeedEffect;
	TOptional<uint16> MotionId;
	bool bChangedMovementMode = false;
};
