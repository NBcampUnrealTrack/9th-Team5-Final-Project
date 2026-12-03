#pragma once

#include "CoreMinimal.h"

class APlayerController;
class APawn;
class UASMapGameFlowComponent;
class UASZoneEffectComponent;
class UWorld;

#if !UE_BUILD_SHIPPING
namespace ASZoneEventDebug
{
	UASMapGameFlowComponent* FindMapFlow(const UWorld* World);
	UASZoneEffectComponent* FindZoneEffects(const UWorld* World);
	FName FindPawnZoneId(const APawn* Pawn);

	FText GetOutsideZoneMessage();
	FText GetReadyPhaseMessage();
	FText GetMapNotRunningMessage();
	FText StartInPlayerZone(const APlayerController& Player, FName EventId);
	FText StopInPlayerZone(const APlayerController& Player);
	FText SetDangerInPlayerZone(const APlayerController& Player, int32 DangerLevel);
}
#endif
