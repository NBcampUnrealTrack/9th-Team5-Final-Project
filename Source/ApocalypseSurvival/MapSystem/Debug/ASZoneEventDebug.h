#pragma once

#include "CoreMinimal.h"

class APlayerController;
class APawn;
class UASZoneEffectComponent;
class UWorld;

#if !UE_BUILD_SHIPPING
namespace ASZoneEventDebug
{
	UASZoneEffectComponent* FindZoneEffects(const UWorld* World);
	FName FindPawnZoneId(const APawn* Pawn);

	FText GetOutsideZoneMessage();
	FText StartInZone(const APlayerController& Player, FName EventId, FName ZoneId);
	FText StopInPlayerZone(const APlayerController& Player);
}
#endif
