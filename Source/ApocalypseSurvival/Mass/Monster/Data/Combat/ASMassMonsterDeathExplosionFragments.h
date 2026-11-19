#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "MassEntityTypes.h"
#include "ASMassMonsterDeathExplosionFragments.generated.h"

class AASMonsterAttackIndicatorActor;
class AActor;
class UNiagaraSystem;

USTRUCT()
struct FASMassMonsterDeathExplosionConfigFragment : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY()
	float Delay = 1.1f;

	UPROPERTY()
	float Radius = 320.0f;

	UPROPERTY()
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

	UPROPERTY(EditAnywhere, Category = "Death Explosion", meta = (ClampMin = "0.0"))
	float Damage = 30.0f;

	UPROPERTY(EditAnywhere, Category = "Death Explosion")
	EASImpactPreset ImpactPreset = EASImpactPreset::Standard;

	UPROPERTY(EditAnywhere, Category = "Death Explosion")
	TObjectPtr<UNiagaraSystem> ImpactVFX;

	/** Non-replicated cosmetic Actor to spawn for the impact. The Niagara system is the fallback. */
	UPROPERTY(EditAnywhere, Category = "Death Explosion")
	TSubclassOf<AActor> ImpactVFXActorClass;

	UPROPERTY(EditAnywhere, Category = "Death Explosion", meta = (ClampMin = "0.01", Units = "s", EditCondition = "ImpactVFXActorClass != nullptr"))
	float ImpactVFXActorLifetime = 0.85f;

	UPROPERTY(EditAnywhere, Category = "Death Explosion", meta = (ClampMin = "0.01"))
	float ImpactVFXScale = 0.65f;
};

USTRUCT()
struct FASMassMonsterDeathExplosionRuntimeFragment : public FMassFragment
{
	GENERATED_BODY()

	double ExplosionTimeSeconds = -1.0;
	FVector Origin = FVector::ZeroVector;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> Indicator;
};
