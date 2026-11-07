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
		// 어느 한쪽에만 적혀 있어도 양쪽 모두 연결된 것으로 본다.
		TSet<const AASMapZone*> LinkedZones;
		for (const AASMapZone* Zone : Zones)
		{
			if (!Zone->GetZoneId().IsNone())
			{
				ZoneIdCounts.FindOrAdd(Zone->GetZoneId())++;
			}
			Zone->ValidateZone(OutErrors, OutWarnings);
			for (const AASMapZone* AdjacentZone : Zone->GetAdjacentZones())
			{
				if (!IsValid(AdjacentZone))
				{
					OutErrors.Add(FString::Printf(TEXT("Zone actor %s lists a null adjacent zone."), *Zone->GetName()));
				}
				else if (AdjacentZone == Zone)
				{
					OutErrors.Add(FString::Printf(TEXT("Zone actor %s lists itself as adjacent."), *Zone->GetName()));
				}
				else if (!Zones.Contains(AdjacentZone))
				{
					OutErrors.Add(FString::Printf(TEXT("Zone actor %s lists an unregistered adjacent zone %s."), *Zone->GetName(), *AdjacentZone->GetName()));
				}
				else
				{
					LinkedZones.Add(Zone);
					LinkedZones.Add(AdjacentZone);
				}
			}
		}
		for (const TPair<FName, int32>& Pair : ZoneIdCounts)
		{
			if (Pair.Value > 1)
			{
				OutErrors.Add(FString::Printf(TEXT("ZoneId '%s' is used by %d zone actors."), *Pair.Key.ToString(), Pair.Value));
			}
		}

		// 인접 정보는 디버그 표시에만 사용하므로 경고만 남긴다.
		for (const AASMapZone* Zone : Zones)
		{
			if (!LinkedZones.Contains(Zone))
			{
				OutWarnings.Add(FString::Printf(TEXT("Zone '%s' has no adjacent zone in the level; adjacency is only used for debug display."), *Zone->GetZoneId().ToString()));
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
