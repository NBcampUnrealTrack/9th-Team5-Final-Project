#pragma once

#include "CoreMinimal.h"

struct FASZoneEventStatus;
struct FASZoneEventWindSettings;

namespace ASZoneEventWind
{
	struct FSample
	{
		float AngleDegrees = 0.0f;
		float Speed = 0.858f;
		float AmbientVolumeScale = 1.0f;
	};

	FSample Sample(const FASZoneEventWindSettings& Settings, const FASZoneEventStatus& Event, double ServerTime);
	FSample SampleLegacyDust(const FASZoneEventStatus& Event, double LocalRealTime);
}
