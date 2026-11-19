#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleStatEffect.generated.h"

class UAbilitySystemComponent;

/** Shared persistent additive equipment effect. No per-module GE assets are required. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleStatEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UASModuleStatEffect();
	static void SetMagnitude(FGameplayEffectSpec& Spec, EASModuleStat Stat, float Value);
	static FGameplayTag GetCoreMagnitudeTag();
	static FGameplayAttribute GetStatAttribute(EASModuleStat Stat);
};

/** Percent bonuses add within the GAS multiplier channel and follow level growth. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModulePercentStatEffect : public UASModuleStatEffect
{
	GENERATED_BODY()
public:
	UASModulePercentStatEffect();
	static void SetPercent(FGameplayEffectSpec& Spec, EASModuleStat Stat, float Ratio);
	/** Also scales the fixed portion of weapon/skill damage; AP-scaled portions already use the attribute. */
	static float GetAttackBonusRatio(const UAbilitySystemComponent* ASC);
};
