#include "Core/Loading/ASMonsterAssetPreloadRoots.h"

#include "Core/Framework/ASGameMode.h"
#include "Core/Loading/ASMonsterPreloadRequest.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapZone.h"

namespace
{
	void AppendUnitRoots(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units, TSet<FSoftObjectPath>& OutRoots)
	{
		for (const FASMonsterSpawnGroupUnitEntry& Unit : Units)
		{
			const FSoftObjectPath Path = Unit.GetSpawnAssetPath();
			if (Unit.Count > 0 && !Path.IsNull())
			{
				OutRoots.Add(Path);
			}
		}
	}
}

const UASMapDefinition* ASMonsterAssetPreloadRoots::FindMapDefinition(const UWorld& World)
{
	if (const UASMapDefinition* Published = UASMapFunctionLibrary::GetMapDefinition(&World))
	{
		return Published;
	}
	if (const AGameModeBase* AuthorityMode = World.GetAuthGameMode())
	{
		const AASGameMode* Mode = Cast<AASGameMode>(AuthorityMode);
		return Mode ? Mode->GetConfiguredMapDefinition() : nullptr;
	}
	const AASGameMode* ModeDefaults = FASMonsterPreloadRequest::FindGameModeDefaults(World);
	return ModeDefaults ? ModeDefaults->GetConfiguredMapDefinition() : nullptr;
}

void ASMonsterAssetPreloadRoots::AppendCampTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots)
{
	if (Table && Table->GetRowStruct() == FASZoneCampRow::StaticStruct())
	{
		Table->ForeachRow<FASZoneCampRow>(TEXT("ZoneMonsterAssetPreload"), [&OutRoots](const FName&, const FASZoneCampRow& Row)
		{
			if (Row.Weight > 0.f)
			{
				AppendUnitRoots(Row.Units, OutRoots);
			}
		});
	}
}

void ASMonsterAssetPreloadRoots::AppendNightWaveTableRoots(const UDataTable* Table, TSet<FSoftObjectPath>& OutRoots)
{
	if (Table && Table->GetRowStruct() == FASZoneNightWaveRow::StaticStruct())
	{
		Table->ForeachRow<FASZoneNightWaveRow>(TEXT("ZoneMonsterAssetPreload"), [&OutRoots](const FName&, const FASZoneNightWaveRow& Row)
		{
			AppendUnitRoots(Row.Units, OutRoots);
		});
	}
}

void ASMonsterAssetPreloadRoots::GatherSpawnRoots(const UASSpawnDefinition& Definition,
	TConstArrayView<const UDataTable*> CampTables, TSet<FSoftObjectPath>& OutRoots)
{
	for (const UDataTable* Table : CampTables)
	{
		AppendCampTableRoots(Table, OutRoots);
	}
	AppendNightWaveTableRoots(Definition.NightWaveTable, OutRoots);
}

bool ASMonsterAssetPreloadRoots::GatherWorldSpawnRoots(const UWorld& World, const UASSpawnDefinition& Definition,
	TSet<FSoftObjectPath>& OutRoots)
{
	TActorIterator<AASMapZone> It(&World);
	if (!It)
	{
		return false;
	}
	TArray<const UDataTable*> CampTables;
	for (; It; ++It)
	{
		CampTables.AddUnique(It->GetCampTable());
	}
	GatherSpawnRoots(Definition, CampTables, OutRoots);
	return true;
}
