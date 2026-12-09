#pragma once

#include "CoreMinimal.h"
#include "Core/Spawn/ASMonsterSpawnBackend.h"
#include "Mass/Monster/Data/ASMassMonsterTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASSpawnSubsystem.generated.h"

class AASMonsterCharacter;
class AASMonsterSpawnPoint;
class APawn;
class UDataTable;
class UMassEntityConfigAsset;
struct FASDayMonsterGroupSelectionEntry;
struct FASMonsterSpawnGroupDataRow;

USTRUCT()
struct FASPendingWaveMonsterSpawn
{
	GENERATED_BODY()

	EASMonsterSpawnBackend SpawnBackend = EASMonsterSpawnBackend::Actor;
	uint32 AudioSpawnGroupId = 0;

	UPROPERTY()
	TSubclassOf<AASMonsterCharacter> MonsterClass;

	UPROPERTY()
	TObjectPtr<UMassEntityConfigAsset> MassEntityConfig;
};

/** 맵 배치 몬스터와 밤 웨이브의 위치 선정·생성·추적을 전담하는 서버 월드 Subsystem. */
UCLASS(Config = Game, DefaultConfig)
class APOCALYPSESURVIVAL_API UASSpawnSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;

	void HandleDayStarted(int32 Day, UDataTable* DaySpawnDataTable, UDataTable* MonsterSpawnGroupDataTable);
	void HandleNightStarted(int32 Day, UDataTable* WaveDataTable, UDataTable* MonsterSpawnGroupDataTable);
	void HandleNightEnded();
	void StopAllSpawning();
	/** DistanceScale > 1이면 최대 스폰 거리와 시도 횟수를 그만큼 늘린다(재시도용). */
	AASMonsterCharacter* SpawnNightBoss(TSubclassOf<AASMonsterCharacter> BossClass, float DistanceScale = 1.0f);
	bool IsWaveSpawnFinished() const {return SpawnedWaveMonsterCount >= TotalWaveMonsterCount;}

private:
	/** 밤 보스 스폰 실패 로그를 몇 번 남겼는지 센다(재시도마다 로그가 쌓이지 않게). */
	int32 BossSpawnFailureCount = 0;

	void SpawnDayUnits(int32 Day, UDataTable* DaySpawnDataTable, UDataTable* MonsterSpawnGroupDataTable);
	int32 SpawnDayGroup(const FASDayMonsterGroupSelectionEntry& GroupSelection, UDataTable* MonsterSpawnGroupDataTable,
		const AASMonsterSpawnPoint& SpawnPoint);
	void StartWave(int32 Day, UDataTable* WaveDataTable, UDataTable* MonsterSpawnGroupDataTable);
	bool AppendWaveGroup(const FASMonsterSpawnGroupDataRow& MonsterGroupData, int32 RepeatCount,
		const FString& SourceName);
	void StopWave();
	void SpawnWaveTick();

	void CachePlacedSpawnPoints();
	TArray<AASMonsterSpawnPoint*> SelectPlacedSpawnPoints(int32 Count) const;
	TArray<FVector> FindDistributedSpawnLocations(const AASMonsterSpawnPoint& SpawnPoint, int32 Count,
		TConstArrayView<FVector> ReservedLocations = {}) const;
	const struct FASMonsterSpawnGroupDataRow* FindMonsterGroupData(UDataTable* MonsterSpawnGroupDataTable,
		int32 GroupIndex) const;
	bool FindWaveSpawnLocations(int32 EnemyCount, TArray<FVector>& OutLocations);
	void GenerateWaveSpawnPoints();
	bool IsNearAnyLivingPlayer(const FVector& Location) const;
	AASMonsterCharacter* SpawnMonster(TSubclassOf<AASMonsterCharacter> MonsterClass, const FTransform& SpawnTransform,
		bool bCanAggroDuringDay, const AASMonsterSpawnPoint* HomeSpawnPoint = nullptr, APawn* InitialBossTarget = nullptr);
	int32 SpawnMassMonsters(UMassEntityConfigAsset& EntityConfig, TConstArrayView<FTransform> SpawnTransforms,
		EASMassMonsterWorldBehavior WorldBehavior, const AASMonsterSpawnPoint* HomeSpawnPoint = nullptr,
		TConstArrayView<uint32> AudioSpawnGroupIds = {});
	int32 CountAliveManagedActorMonsters();

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Boss", meta = (ClampMin = "0.0", Units = "cm"))
	float BossSpawnPreferredMinDistance = 1200.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Boss", meta = (ClampMin = "0.0", Units = "cm"))
	float BossSpawnMaxDistance = 2000.0f;

	/** 보스 캡슐이 NavMesh 바닥에서 이 높이 이상 벗어난 곳(소품·바위 위)에 걸리면 그 후보 위치를 쓰지 않는다. */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Boss", meta = (ClampMin = "0.0", Units = "cm"))
	float BossSpawnGroundHeightTolerance = 30.0f;

	/** 플레이어와 충분히 떨어진 곳에 만들 밤 웨이브 후보 위치 설정. */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "0.0", Units = "cm"))
	float WaveSpawnMinDistance = 2500.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "1"))
	int32 WaveSpawnPointCount = 30;

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "0.0", Units = "cm"))
	float WaveSpawnPointMinSpacing = 1500.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "1"))
	int32 WaveEnemiesPerSpawnPoint = 5;

	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "0.0", Units = "cm"))
	float WaveSpawnScatterRadius = 300.0f;

	/** 같은 웨이브에서 생성되는 몬스터 중심점 사이의 최소 수평 간격. */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn|Wave", meta = (ClampMin = "0.0", Units = "cm"))
	float WaveMonsterMinSpawnSpacing = 110.0f;

	TArray<TWeakObjectPtr<AASMonsterSpawnPoint>> PlacedSpawnPoints;
	TArray<FVector> GeneratedWaveSpawnPoints;
	TSet<TWeakObjectPtr<AASMonsterCharacter>> ManagedMonsters;

	FTimerHandle WaveSpawnTimerHandle;
	int32 TotalWaveMonsterCount = 0;
	int32 SpawnedWaveMonsterCount = 0;
	int32 ActiveWaveSpawnBatchSize = 1;
	float ActiveWaveSpawnInterval = 0.25f;

	UPROPERTY(Transient)
	TArray<FASPendingWaveMonsterSpawn> PendingWaveMonsters;
};
