#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "UObject/SoftObjectPath.h"

class IAssetRegistry;

namespace ASMonsterAssetPreload
{
	/** Collects loadable runtime objects through hard dependencies and up to two soft dependencies per path. */
	void GatherDependencies(IAssetRegistry& Registry, TConstArrayView<FSoftObjectPath> Roots, TArray<FSoftObjectPath>& OutAssets);
}
