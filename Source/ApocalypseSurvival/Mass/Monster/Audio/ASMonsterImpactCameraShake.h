#pragma once

#include "Camera/CameraShakeBase.h"
#include "ASMonsterImpactCameraShake.generated.h"

UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterImpactCameraShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UASMonsterImpactCameraShake(const FObjectInitializer& ObjectInitializer);
};
