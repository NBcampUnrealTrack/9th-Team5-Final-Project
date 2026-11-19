#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterSlowFieldAbility.h"
#include "ASVenomSpiderSlowFieldAbility.generated.h"

/** 독거미가 Tail 동작으로 예측 지점에 감속 장판을 투척하는 패턴. */
UCLASS()
class APOCALYPSESURVIVAL_API UASVenomSpiderSlowFieldAbility : public UASMonsterSlowFieldAbility
{
	GENERATED_BODY()

public:
	UASVenomSpiderSlowFieldAbility();
};
