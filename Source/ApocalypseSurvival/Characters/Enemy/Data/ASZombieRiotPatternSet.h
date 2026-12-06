#pragma once

#include "Characters/Enemy/Data/ASZombieElitePatternSet.h"
#include "ASZombieRiotPatternSet.generated.h"

class AASMonsterAttackIndicatorActor;
class UAnimMontage;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZombieRiotShieldBashConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0"))
	float Damage = 15.0f;

	/** How far the shield-width rectangle extends in front of the shield when the dash ends. */
	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "1", Units = "cm"))
	float ForwardHitDistance = 125.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Dash", meta = (ClampMin = "0", Units = "cm"))
	float DashDistance = 200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Dash", meta = (ClampMin = "0.01", Units = "s"))
	float DashDuration = 0.25f;

	/** How long before impact the facing stops tracking the target. */
	UPROPERTY(EditDefaultsOnly, Category = "Dash", meta = (ClampMin = "0", Units = "s"))
	float FacingLockLeadTime = 0.2f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float WindupTime = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float RecoveryTime = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float StaggerTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Bash Coordination", meta = (ClampMin = "0", Units = "s"))
	float BashStartSeparation = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat|Bash Coordination", meta = (ClampMin = "0", Units = "cm"))
	float BashSeparationRadius = 1500.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "cm"))
	float KnockbackDistance = 400.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "cm"))
	float KnockbackHeight = 55.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0.01", Units = "s"))
	float KnockbackTime = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PushMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0", Units = "cm"))
	float PushReach = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0", Units = "s"))
	float PushThrustTime = 0.22f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag CueTag;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASZombieRiotPatternSet : public UASZombieElitePatternSet
{
	GENERATED_BODY()

public:
	UASZombieRiotPatternSet();
};
