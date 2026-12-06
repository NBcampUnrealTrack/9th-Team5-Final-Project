#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASZoneLootSpawnSubsystem.generated.h"

class AASLootChest;
class AASMapZone;
class ULevel;

/**
 * 서버 전용. 매일 낮 시작에 직접 생성한 상자를 제거하고 구역의 현재 위험도와
 * ChestTable/ChestSpawnPoints에 따라 새로 배치한다. 실제 생성은 UASLootSpawnSubsystem에 위임한다.
 * 월드에 남아 있는 모든 상자의 마커를 공유 맵 상태에 기록한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneLootSpawnSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	bool IsActive() const { return !Zones.IsEmpty(); }

	/** 첫 호출에서 활성화를 결정한다. GameMode는 비활성 상태에서도 호출한다. */
	void HandleDayStarted(int32 Day);

	int32 GetSpawnedChestCount() const;

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	struct FZone
	{
		TWeakObjectPtr<AASMapZone> Zone;
		TArray<FASZoneChestRow> Rows;
	};

	void Activate();
	void DestroySpawnedChests();
	struct FTrackedLootChest
	{
		int32 Id = 0;
		bool bOpened = false;
	};

	void TrackLootChest(AActor* Actor);
	void HandleLevelAdded(ULevel* Level, UWorld* World);

	UFUNCTION()
	void HandleLootInteraction(AASLootChest* Chest, AActor* Interactor);

	void PublishLootChestMarkers();
	bool GetZoneDanger(FName ZoneId, int32& OutDanger) const;

	TArray<FZone> Zones;
	TArray<TWeakObjectPtr<AASLootChest>> SpawnedChests;
	FTimerHandle LootChestMarkerTimer;
	FDelegateHandle ChestSpawnHandle;
	FDelegateHandle LevelAddedHandle;
	TMap<TWeakObjectPtr<AASLootChest>, FTrackedLootChest> TrackedLootChests;
	int32 NextLootChestMarkerId = 1;
	FRandomStream Random;
	bool bActivationAttempted = false;
};
