#include "MapSystem/Spawn/ASZoneLootSpawnSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/Loot/ASLootSpawnSubsystem.h"
#include "MapSystem/Spawn/ASSpawnPointTypes.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "TimerManager.h"

bool UASZoneLootSpawnSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASZoneLootSpawnSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (UASMapFunctionLibrary::LevelHasMapZones(&InWorld))
	{
		// Subscribe before play and before spawned actors initialize, even between marker publishes.
		ChestSpawnHandle = InWorld.AddOnActorPreSpawnInitialization(
			FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::TrackLootChest));
		LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &ThisClass::HandleLevelAdded);
		for (TActorIterator<AASLootChest> It(&InWorld); It; ++It)
		{
			TrackLootChest(*It);
		}
		InWorld.GetTimerManager().SetTimer(LootChestMarkerTimer, this, &UASZoneLootSpawnSubsystem::PublishLootChestMarkers, 0.5f, true);
	}
}

void UASZoneLootSpawnSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LootChestMarkerTimer);
		World->RemoveOnActorPreSpawnInitialization(ChestSpawnHandle);
	}
	FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	for (const auto& Entry : TrackedLootChests)
	{
		if (AASLootChest* Chest = Entry.Key.Get())
		{
			Chest->OnLootInteractionRequested.RemoveDynamic(this, &ThisClass::HandleLootInteraction);
		}
	}
	TrackedLootChests.Reset();
	Zones.Reset();
	SpawnedChests.Reset();
	Super::Deinitialize();
}

void UASZoneLootSpawnSubsystem::TrackLootChest(AActor* Actor)
{
	AASLootChest* Chest = Cast<AASLootChest>(Actor);
	if (!IsValid(Chest) || !Chest->HasAuthority())
	{
		return;
	}

	const TWeakObjectPtr<AASLootChest> Key(Chest);
	if (!TrackedLootChests.Contains(Key))
	{
		TrackedLootChests.Add(Key, { NextLootChestMarkerId++, false });
		Chest->OnLootInteractionRequested.AddDynamic(this, &ThisClass::HandleLootInteraction);
	}
}

void UASZoneLootSpawnSubsystem::HandleLevelAdded(ULevel* Level, UWorld* World)
{
	if (!Level || World != GetWorld())
	{
		return;
	}

	for (AActor* Actor : Level->Actors)
	{
		TrackLootChest(Actor);
	}
}

void UASZoneLootSpawnSubsystem::HandleLootInteraction(AASLootChest* Chest, AActor* Interactor)
{
	if (FTrackedLootChest* TrackedChest = TrackedLootChests.Find(TWeakObjectPtr<AASLootChest>(Chest)))
	{
		TrackedChest->bOpened = true;
	}
}

void UASZoneLootSpawnSubsystem::PublishLootChestMarkers()
{
	UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!MapState)
	{
		return;
	}

	for (auto It = TrackedLootChests.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}

	TArray<FASLootChestMarkerState> Markers;
	for (TActorIterator<AASLootChest> It(GetWorld()); It; ++It)
	{
		AASLootChest* Chest = *It;
		// 빈 상자는 게임이 잠시 뒤 제거하므로 상자가 있는 동안만 목록에 둔다.
		if (!IsValid(Chest) || !Chest->HasAuthority() || Chest->IsActorBeingDestroyed())
		{
			continue;
		}

		TrackLootChest(Chest);
		const FTrackedLootChest& TrackedChest = TrackedLootChests.FindChecked(TWeakObjectPtr<AASLootChest>(Chest));
		FASLootChestMarkerState& Marker = Markers.AddDefaulted_GetRef();
		Marker.ChestId = TrackedChest.Id;
		Marker.Location = Chest->GetActorLocation();
		Marker.bOpened = TrackedChest.bOpened;
	}

	Markers.Sort([](const FASLootChestMarkerState& A, const FASLootChestMarkerState& B)
	{
		return A.ChestId < B.ChestId;
	});
	MapState->ServerWriteLootChestMarkers(Markers);
}

void UASZoneLootSpawnSubsystem::Activate()
{
	// 매치당 첫 낮에 한 번만 시도한다. 맵을 스트리밍하지 않아 이후 로드된 구역은 수집하지 않는다.
	bActivationAttempted = true;
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!MapState || !MapState->IsMapReady())
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneChest] Map is not ready; zone chests stay inactive and the existing path is used for this match."));
		return;
	}
	Random.GenerateNewSeed();
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld)
	{
		return;
	}
	for (AASMapZone* Zone : MapWorld->GetZones())
	{
		if (!Zone->GetChestTable() && Zone->GetChestSpawnPointEntries().IsEmpty())
		{
			continue;
		}
		TArray<FString> Warnings;
		const bool bValidTable = Zone->ValidateChestTable(Warnings);
		for (const FString& Warning : Warnings)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneChest] %s"), *Warning);
		}
		if (!bValidTable)
		{
			continue;
		}
		TArray<FASZoneChestRow*> RowPointers;
		Zone->GetChestTable()->GetAllRows(TEXT("ZoneSpawnChests"), RowPointers);
		// 매치 도중 테이블을 재임포트해도 복사한 배치 규칙은 바뀌지 않는다.
		TArray<FASZoneChestRow> Rows;
		for (const FASZoneChestRow* Row : RowPointers)
		{
			Rows.Add(*Row);
		}
		// 깔 수 있는 그룹이 없는 구역을 등록하면 기존 상자 경로만 꺼지므로 활성 구역으로 세지 않는다.
		if (!ASSpawnRules::HasPlaceableChestGroup(Rows, Zone->GetChestSpawnPointEntries()))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneChest] Zone '%s': no chest point matches a ChestTable row; this zone's chests are disabled."),
				*Zone->GetZoneId().ToString());
			continue;
		}
		FZone& Entry = Zones.AddDefaulted_GetRef();
		Entry.Zone = Zone;
		Entry.Rows = MoveTemp(Rows);
	}
}

void UASZoneLootSpawnSubsystem::HandleDayStarted(int32 Day)
{
	if (!bActivationAttempted)
	{
		Activate();
	}
	if (!IsActive())
	{
		return;
	}

	DestroySpawnedChests();
	UASLootSpawnSubsystem* Loot = GetWorld()->GetSubsystem<UASLootSpawnSubsystem>();
	if (!Loot)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneChest] Loot spawn subsystem is unavailable."));
	}
	for (const FZone& Entry : Zones)
	{
		AASMapZone* Zone = Entry.Zone.Get();
		if (!Zone || !Loot)
		{
			continue;
		}
		int32 Danger;
		if (!GetZoneDanger(Zone->GetZoneId(), Danger))
		{
			UE_LOG(LogApocalypseSurvival, Verbose, TEXT("[ZoneChest] Zone '%s': danger is unavailable on day %d."),
				*Zone->GetZoneId().ToString(), Day);
			continue;
		}
		const TArray<FASZoneChestPointEntry> Points = Zone->GetChestSpawnPointEntries();
		const TArray<ASSpawnRules::FASZoneChestPlacement> Placements = ASSpawnRules::PlanZoneChests(Entry.Rows, Points, Danger, Random);
		for (const ASSpawnRules::FASZoneChestPlacement& Placement : Placements)
		{
			const FASLootSpawnBatchResult Result = Loot->SpawnChestsAtTransforms(Placement.Row->LootPreset,
				Placement.Transforms, static_cast<int32>(Random.GetUnsignedInt()), 0.0f);
			for (const TObjectPtr<AASLootChest>& Chest : Result.Chests)
			{
				SpawnedChests.Add(Chest.Get());
			}
			if (Result.Status != EASLootSpawnBatchStatus::Success)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneChest] Zone '%s': GroupId %d requested %d, spawned %d: %s"),
					*Zone->GetZoneId().ToString(), Placement.Row->GroupId, Result.RequestedCount, Result.Chests.Num(), *Result.ErrorMessage);
			}
		}
	}
	UE_LOG(LogApocalypseSurvival, Log, TEXT("[ZoneChest] Day %d: spawned %d chest(s) in %d zone(s)."),
		Day, GetSpawnedChestCount(), Zones.Num());
}

void UASZoneLootSpawnSubsystem::DestroySpawnedChests()
{
	for (const TWeakObjectPtr<AASLootChest>& Entry : SpawnedChests)
	{
		AASLootChest* Chest = Entry.Get();
		if (IsValid(Chest) && !Chest->IsActorBeingDestroyed())
		{
			Chest->Destroy();
		}
	}
	SpawnedChests.Reset();
}

int32 UASZoneLootSpawnSubsystem::GetSpawnedChestCount() const
{
	int32 Count = 0;
	for (const TWeakObjectPtr<AASLootChest>& Entry : SpawnedChests)
	{
		const AASLootChest* Chest = Entry.Get();
		if (IsValid(Chest) && !Chest->IsActorBeingDestroyed())
		{
			++Count;
		}
	}
	return Count;
}

bool UASZoneLootSpawnSubsystem::GetZoneDanger(FName ZoneId, int32& OutDanger) const
{
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	FASZoneRuntimeState ZoneState;
	if (!State || !State->GetZoneState(ZoneId, ZoneState))
	{
		return false;
	}
	OutDanger = ZoneState.DangerLevel;
	return true;
}
