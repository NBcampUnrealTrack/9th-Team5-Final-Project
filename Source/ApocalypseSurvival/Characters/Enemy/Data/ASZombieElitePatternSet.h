#pragma once

#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "ASZombieElitePatternSet.generated.h"

class UAnimMontage;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZombieEliteMeleeConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "cm"))
	float HitRadius = 200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "1", ClampMax = "360", Units = "deg"))
	float HitAngleDegrees = 90.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float WindupTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0", Units = "s"))
	float RecoveryTime = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Combat")
	EASImpactPreset ImpactPreset = EASImpactPreset::Standard;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, Category = "Presentation")
	FGameplayTag CueTag;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASZombieElitePatternSet : public UASMonsterPatternSet
{
	GENERATED_BODY()

protected:
	UASZombieElitePatternSet();
	void AddBasicMelee(FGameplayTag PatternId);
};
