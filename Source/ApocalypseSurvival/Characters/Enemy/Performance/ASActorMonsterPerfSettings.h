#pragma once

#include "Engine/DeveloperSettings.h"
#include "ASActorMonsterPerfSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Actor Monster Performance"))
class APOCALYPSESURVIVAL_API UASActorMonsterPerfSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0.01", Units = "s"))
	float DistanceRefreshInterval = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0", Units = "cm"))
	float NearDistance = 3000.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0", Units = "cm"))
	float MidDistance = 6000.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0", Units = "s"))
	float MidTickInterval = 0.066f;

	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0", Units = "s"))
	float FarTickInterval = 0.2f;

	UPROPERTY(Config, EditAnywhere, Category = "Distance Tick", meta = (ClampMin = "0", Units = "s"))
	float RecentHitFullRateTime = 3.0f;
};
