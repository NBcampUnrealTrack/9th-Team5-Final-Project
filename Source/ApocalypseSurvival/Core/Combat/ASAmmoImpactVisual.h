#pragma once

#include "CoreMinimal.h"
#include "ASAmmoImpactVisual.generated.h"

class UFXSystemAsset;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASAmmoImpactVisual
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Ammo|Visual")
	TSoftObjectPtr<UFXSystemAsset> Effect;

	/** Optional cosmetic volume Blueprint. Effect is used when volume rendering is unavailable. */
	UPROPERTY(EditAnywhere, Category = "Ammo|Visual")
	TSoftClassPtr<AActor> VolumeEffectClass;

	/** Play the particle hit immediately, including while the volume's frames stream in. */
	UPROPERTY(EditAnywhere, Category = "Ammo|Visual")
	bool bPlayEffectWithVolume = false;

	UPROPERTY(EditAnywhere, Category = "Ammo|Visual", meta = (ClampMin = "0.01"))
	float Scale = 1.0f;

	/** Size of the authored blast. Zero keeps the configured scale independent of damage radius. */
	UPROPERTY(EditAnywhere, Category = "Ammo|Visual", meta = (ClampMin = "0.0", Units = "cm"))
	float ReferenceRadius = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Ammo|Visual", meta = (Units = "cm"))
	float HeightOffset = 0.0f;

	/** Maximum time the impact effect remains in the world. */
	UPROPERTY(EditAnywhere, Category = "Ammo|Visual", meta = (ClampMin = "0.1", Units = "s"))
	float Lifetime = 2.0f;

	static bool CanPlayVolume(const UWorld& World);
	void PrefetchVolumeStart() const;
};
