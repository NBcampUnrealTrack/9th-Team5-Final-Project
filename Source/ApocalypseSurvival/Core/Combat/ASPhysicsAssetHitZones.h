#pragma once

#include "CoreMinimal.h"

class USkeletalMeshComponent;
struct FASCombatTargetQuery;

namespace ASPhysicsAssetHitZones
{
	/** Tests projected Physics Asset bodies that overlap the attack's vertical span. */
	bool FindHit(const USkeletalMeshComponent& Mesh, const FASCombatTargetQuery& Query,
		double MinZ, double MaxZ, FVector& OutHitLocation);
}
