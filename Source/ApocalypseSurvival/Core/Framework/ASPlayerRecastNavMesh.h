#pragma once

#include "NavMesh/RecastNavMesh.h"
#include "ASPlayerRecastNavMesh.generated.h"

/** Recast configuration for the player capsule, independent of the default agent. */
UCLASS(Config = Engine, NotPlaceable)
class AASPlayerRecastNavMesh final : public ARecastNavMesh
{
	GENERATED_BODY()
};
