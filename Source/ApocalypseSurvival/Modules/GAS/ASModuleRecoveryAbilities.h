#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "Modules/GAS/ASModulePassiveAbility.h"
#include "ASModuleRecoveryAbilities.generated.h"

struct FOnAttributeChangeData;

/** Instant recovery goes through GAS so resource clamping and replication stay consistent. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleRecoveryEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UASModuleRecoveryEffect();
};

UCLASS()
class APOCALYPSESURVIVAL_API UASModuleCombatCycleAbility : public UASModulePassiveAbility
{
	GENERATED_BODY()
public:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
protected:
	/** Minimum time between kill-triggered recoveries. Recovery amount comes from Module CoreValue. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Module|Recovery", meta = (ClampMin = "0.0", Units = "s"))
	float RecoveryInterval = 1.0f;

private:
	void OnEnemyKilled(const FGameplayEventData* Payload);
	FDelegateHandle KillDelegate;
	double NextRecoveryTime = 0.0;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASModuleEmergencyRepairAbility : public UASModulePassiveAbility
{
	GENERATED_BODY()
public:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Module|Recovery", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float TriggerHealthRatio = 0.3f;

	/** Total recovery duration. Module CoreValue is the total fraction of maximum health restored. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Module|Recovery", meta = (ClampMin = "0.01", Units = "s"))
	float RecoveryDuration = 5.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Module|Recovery", meta = (ClampMin = "1"))
	int32 RecoveryTickCount = 5;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Module|Recovery", meta = (ClampMin = "0.0", Units = "s"))
	float Cooldown = 45.0f;

private:
	void OnHealthChanged(const FOnAttributeChangeData& Data);
	void RecoverHealth();
	FDelegateHandle HealthDelegate;
	FTimerHandle RecoveryTimer;
	double NextRecoveryTime = 0.0;
	float RecoveryPerTick = 0.0f;
	int32 RemainingTicks = 0;
};
