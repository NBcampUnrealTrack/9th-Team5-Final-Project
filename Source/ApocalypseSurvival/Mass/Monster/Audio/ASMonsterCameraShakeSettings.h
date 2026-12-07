#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASMonsterCameraShakeSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Monster Camera Shake"))
class APOCALYPSESURVIVAL_API UASMonsterCameraShakeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "CameraShake")
	bool bEnableMonsterCameraShake;

	UPROPERTY(Config, EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0"))
	float GlobalScale;

	UPROPERTY(Config, EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0"))
	float ReplaceRatio;

	UPROPERTY(Config, EditAnywhere, Category = "CameraShake", meta = (ClampMin = "0"))
	float MinEffectiveScale;
};
