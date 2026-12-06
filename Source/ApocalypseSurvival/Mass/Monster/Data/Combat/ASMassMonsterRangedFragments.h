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

	/** 공이 끝나는 자리의 효과(패턴의 ImpactVFX). 비어 있으면 투사체의 DefaultImpactVFX. */
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ImpactVFX;

	UPROPERTY()
	float ImpactVFXScale = 1.15f;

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
