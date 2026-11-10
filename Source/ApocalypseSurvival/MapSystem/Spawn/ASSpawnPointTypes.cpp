#include "MapSystem/Spawn/ASSpawnPointTypes.h"

FASZoneSpawnSettings::FASZoneSpawnSettings()
{
	Home.LeashRadius = 2000.0f;
	Home.ReturnAcceptanceRadius = 100.0f;
	Home.DetectionRadius = 1000.0f;
	Home.LoseTargetRadius = 1400.0f;
	Home.ReturnHealthPercentPerSecond = 5.0f;
	Home.ReturnMoveSpeedMultiplier = 3.0f;
}
