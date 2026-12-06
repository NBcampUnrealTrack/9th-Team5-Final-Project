#pragma once

#include "Characters/Enemy/Data/ASZombieElitePatternSet.h"
#include "ASZombieBrutePatternSet.generated.h"

class AASMonsterAttackIndicatorActor;

UENUM(BlueprintType)
enum class EASZombieBruteGrabFinishMode : uint8
{
	Slam,
	Throw
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZombieBruteGrabConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "0.01", Units = "s"))
	float WindupTime = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "1", Units = "cm/s"))
	float ChargeSpeed = 1200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "1", Units = "cm"))
	float ChargeDistance = 1500.0f;

	/** Scale the grab box and telegraph across the charge direction. */
	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "1.0"))
	float ChargeGrabWidthScale = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "0.005", Units = "s"))
	float ChargeStepInterval = 1.0f / 60.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge")
	TEnumAsByte<ECollisionChannel> BlockerTraceChannel = ECC_MAX;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "0.01", Units = "s"))
	float WallStunDuration = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "1"))
	float WallDamageMultiplier = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Charge", meta = (ClampMin = "0.01", Units = "s"))
	float MissRecoveryTime = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	FName GrabSocket = TEXT("hand_r");

	/** Player feet relative to the Brute's capsule bottom, measured along the Brute's forward, right and up axes. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (Units = "cm"))
	FVector GrabFeetOffset = FVector(70.0, 0.0, 40.0);

	/** Final victim feet height measured from the same floor point as GrabFeetOffset.Z. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0", Units = "cm"))
	float GrabLiftHeight = 40.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float GrabLiftDuration = 0.30f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab")
	EASZombieBruteGrabFinishMode FinishMode = EASZombieBruteGrabFinishMode::Slam;

	/** Time from capture to release in Throw mode. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float HoldDuration = 2.5f;

	/** Time spent holding the victim at the top of the lift in Slam mode. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0.01", Units = "s"))
	float SlamHoldDuration = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0.01", Units = "s"))
	float SlamWindupTime = 0.30f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0", Units = "s"))
	float SlamRecoveryTime = 1.0f;

	/** Normalized point in GrabSlamMontage where the hands reach the floor. */
	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0.01", ClampMax = "0.99"))
	float SlamImpactMontageFraction = 0.33f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0"))
	float SlamLandingDamage = 25.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0.01", Units = "s"))
	float SlamDescentDuration = 0.50f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab|Slam", meta = (ClampMin = "0.01", Units = "s"))
	float SlamKnockdownDuration = 0.80f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0", Units = "s"))
	float GrabRecoveryTail = 0.50f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float HoldDamageInterval = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0"))
	float HoldTickDamage = 5.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01"))
	float RescueDamageThreshold = 200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float RescueStunDuration = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float RescueKnockdownDuration = 0.75f;

	UPROPERTY(EditDefaultsOnly, Category = "Grab", meta = (ClampMin = "0.01", Units = "s"))
	float GrabImmunityDuration = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1", Units = "cm"))
	float ThrowSearchRadius = 800.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1", ClampMax = "180", Units = "deg"))
	float ThrowCrowdAngle = 90.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "1", Units = "cm"))
	float ThrowDistance = 600.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0", Units = "cm"))
	float ThrowArcHeight = 100.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.01", Units = "s"))
	float ThrowFlightDuration = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0", ClampMax = "20", Units = "deg"))
	float ThrowVisualPitchDegrees = 15.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0"))
	float ThrowLandingDamage = 20.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Throw", meta = (ClampMin = "0.01", Units = "s"))
	float ThrowKnockdownDuration = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0", Units = "s"))
	float GrabTransitionTime = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation", meta = (ClampMin = "0", Units = "s"))
	float ThrowRecoveryTime = 0.6f;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag CueTag;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> ChargeStartMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> ChargeLoopMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GrabMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> LiftMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> HoldMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> ThrowMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> GrabSlamMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> MissRecoveryMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> WallStunMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> RescueStunMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PlayerStruggleMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PlayerHeldMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PlayerThrownMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PlayerSlammedMontage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> PlayerGetUpMontage;
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZombieBruteSlamConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0.01", Units = "s"))
	float WindupTime = 0.9f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "1", Units = "cm"))
	float Radius = 400.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0"))
	float Damage = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float RecoveryTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag CueTag;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASZombieBrutePatternSet : public UASZombieElitePatternSet
{
	GENERATED_BODY()

public:
	UASZombieBrutePatternSet();
};
