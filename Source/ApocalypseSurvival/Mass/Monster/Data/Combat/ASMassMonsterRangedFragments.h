#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassMonsterRangedFragments.generated.h"

class UGameplayEffect;
class UNiagaraSystem;
struct FASMassMonsterCombatFragment;

/** Shared settings resolved from the Entity Config's optional single-shot pattern. */
USTRUCT()
struct FASMassMonsterRangedConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ProjectileVFX;

	UPROPERTY()
	TSubclassOf<UGameplayEffect> OnHitStatusEffect;

	UPROPERTY()
	FVector MuzzleOffset = FVector::ZeroVector;

	UPROPERTY()
	float Windup = 0.0f;

	UPROPERTY()
	float AimRotationRateDegrees = 360.0f;

	UPROPERTY()
	float Recovery = 0.0f;

	UPROPERTY()
	float CollisionRadius = 20.0f;

	UPROPERTY()
	float ProjectileScale = 1.0f;

	UPROPERTY()
	float AttackPowerScale = 1.0f;

	UPROPERTY()
	float BaseDamage = 0.0f;

	UPROPERTY()
	bool bStopOnWorldStatic = false;

	FVector GetMuzzleLocation(const FTransform& EntityTransform) const
	{
		return EntityTransform.TransformPositionNoScale(MuzzleOffset);
	}
};

USTRUCT()
struct FASMassMonsterRangedRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector LockedDirection = FVector::ForwardVector;
	FASTargetHandle Target;
	double WaitingSince = -1.0;
};

namespace ASMassMonsterRanged
{
	bool IsMovementLocked(const FASMassMonsterCombatFragment& Combat, double CurrentTime);
}
