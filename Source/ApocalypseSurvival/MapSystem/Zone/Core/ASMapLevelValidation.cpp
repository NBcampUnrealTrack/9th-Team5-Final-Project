#include "MapSystem/Zone/Core/ASMapLevelValidation.h"

#include "MapSystem/Shared/ASMapShapeUtils.h"
#include "MapSystem/Zone/ASMapZone.h"

namespace ASMapLevelValidation
{
	bool ValidateZones(const TArray<AASMapZone*>& Zones, TArray<FString>& OutErrors, TArray<FString>& OutWarnings)
	{
		const int32 InitialErrorCount = OutErrors.Num();
		if (Zones.IsEmpty())
		{
			OutErrors.Add(TEXT("ValidateLevel: no zone actors in the level."));
		}
		TMap<FName, int32> ZoneIdCounts;
		for (const AASMapZone* Zone : Zones)
		{
			if (!Zone->GetZoneId().IsNone())
			{
				ZoneIdCounts.FindOrAdd(Zone->GetZoneId())++;
			}
			Zone->ValidateZone(OutErrors, OutWarnings);
		}
		for (const TPair<FName, int32>& Pair : ZoneIdCounts)
		{
			if (Pair.Value > 1)
			{
				OutErrors.Add(FString::Printf(TEXT("ZoneId '%s' is used by %d zone actors."), *Pair.Key.ToString(), Pair.Value));
			}
		}
		return OutErrors.Num() == InitialErrorCount;
	}

	void FindOverlappingZones(const TArray<AASMapZone*>& Zones, TArray<TPair<const AASMapZone*, const AASMapZone*>>& OutPairs)
	{
		OutPairs.Reset();
		for (int32 IndexA = 0; IndexA < Zones.Num(); ++IndexA)
		{
			const AASMapZone* ZoneA = Zones[IndexA];
			if (ZoneA->GetZoneId().IsNone())
			{
				continue;
			}
			const TArray<TArray<FVector2D>>& OutlinesA = ZoneA->GetAreaOutlines();
			for (int32 IndexB = IndexA + 1; IndexB < Zones.Num(); ++IndexB)
			{
				const AASMapZone* ZoneB = Zones[IndexB];
				if (ZoneB->GetZoneId().IsNone())
				{
					continue;
				}
				const TArray<TArray<FVector2D>>& OutlinesB = ZoneB->GetAreaOutlines();
				const bool bOverlaps = OutlinesA.ContainsByPredicate([&OutlinesB](const TArray<FVector2D>& OutlineA)
				{
					return OutlinesB.ContainsByPredicate([&OutlineA](const TArray<FVector2D>& OutlineB)
					{
						return ASMapShapeUtils::OutlinesOverlap(OutlineA, OutlineB);
					});
				});
				if (bOverlaps)
				{
					OutPairs.Emplace(ZoneA, ZoneB);
				}
			}
		}
	}
}
