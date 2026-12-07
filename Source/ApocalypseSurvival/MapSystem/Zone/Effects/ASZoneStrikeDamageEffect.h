#pragma once

#include "CoreMinimal.h"
#include "GAS/Effects/ASDamageGameplayEffect.h"
#include "ASZoneStrikeDamageEffect.generated.h"

/** 구역 낙뢰가 플레이어와 몬스터에게 주는 즉발 Health 피해. 피해량은 Data.Damage로 받는다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneStrikeDamageEffect : public UASDamageGameplayEffect
{
	GENERATED_BODY()

public:
	UASZoneStrikeDamageEffect();
};
