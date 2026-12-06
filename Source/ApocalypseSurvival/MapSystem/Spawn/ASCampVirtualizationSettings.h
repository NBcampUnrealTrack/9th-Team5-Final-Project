#pragma once

#include "Engine/DeveloperSettings.h"
#include "ASCampVirtualizationSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Camp Virtualization"))
class APOCALYPSESURVIVAL_API UASCampVirtualizationSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = Camp, meta = (ClampMin = "0.01", Units = "s"))
	float ObserverCheckInterval = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = Camp, meta = (ClampMin = "0", Units = "cm"))
	float MinimumMaterializeRadius = 4500.0f;

	UPROPERTY(Config, EditAnywhere, Category = Camp, meta = (ClampMin = "0", Units = "cm"))
	float VisionMargin = 1500.0f;

	UPROPERTY(Config, EditAnywhere, Category = Camp, meta = (ClampMin = "0", Units = "cm"))
	float VirtualizeRadiusPadding = 3000.0f;

	UPROPERTY(Config, EditAnywhere, Category = Camp, meta = (ClampMin = "0", Units = "s"))
	float VirtualizeDelay = 10.0f;
};
