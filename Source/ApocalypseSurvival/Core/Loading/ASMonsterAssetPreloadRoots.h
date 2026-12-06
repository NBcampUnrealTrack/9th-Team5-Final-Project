#pragma once

#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "UObject/SoftObjectPath.h"

class UASMapDefinition;
class UASSpawnDefinition;
class UDataTable;
class UWorld;

namespace ASMonsterAssetPreloadRoots
{
	const UASMapDefinition* FindMapDefinition(const UWorld& World);

	void AppendCampTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots);
	void AppendNightWaveTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots);

	/** Collects camp and night-wave roots from the supplied spawn data. */
	void GatherSpawnRoots(const UASSpawnDefinition& Definition, TConstArrayView<const UDataTable*> CampTables,
		TSet<FSoftObjectPath>& OutRoots);

	/** Returns false for worlds without resident map zones. */
	bool GatherWorldSpawnRoots(const UWorld& World, const UASSpawnDefinition& Definition,
		TSet<FSoftObjectPath>& OutRoots);
}
