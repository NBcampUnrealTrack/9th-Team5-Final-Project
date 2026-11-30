#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "ASHealGameplayEffect.generated.h"

/**
 * 즉발 체력 회복. 회복량은 SetByCaller(Data.Heal, 양수)로 넣는다.
 * 에셋 없이 C++에서 바로 쓰는 공용 회복 GE (피흡 등).
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASHealGameplayEffect : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UASHealGameplayEffect();
};
