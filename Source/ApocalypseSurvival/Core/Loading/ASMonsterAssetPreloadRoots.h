#pragma once

#include "Containers/Set.h"
#include "UObject/SoftObjectPath.h"

class UASMapDefinition;
class UDataTable;
class UWorld;

namespace ASMonsterAssetPreloadRoots
{
	const UASMapDefinition* FindMapDefinition(const UWorld& World);

	void AppendCampTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots);
	void AppendNightWaveTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots);
}
