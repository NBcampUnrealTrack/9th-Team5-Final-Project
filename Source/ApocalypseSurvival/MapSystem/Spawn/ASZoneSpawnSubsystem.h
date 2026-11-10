#pragma once

#include "CoreMinimal.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "MapSystem/Spawn/ASSpawnPointTypes.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "Mass/EntityHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASZoneSpawnSubsystem.generated.h"

class AASMapZone;
class AASMonsterCharacter;
class UASMapDefinition;
class UASSpawnDefinition;
class UMassEntityConfigAsset;
class UNavigationSystemV1;

/** 서버의 구역별 낮 캠프와 전역 밤 웨이브 생성을 관리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASZoneSpawnSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 스폰 정의 검증을 통과해 기존 스폰 경로 대신 구역 스폰이 활성화되었는지 반환한다. */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	bool IsActive() const { return SpawnDefinition != nullptr; }

	/** 첫 호출에서 활성화를 결정한다. GameMode는 비활성 상태에서도 호출한다. */
	void HandleDayStarted(int32 Day);

	void HandleNightStarted(int32 Day);

	void HandleNightEnded();

	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category = "AS|Spawn")
	bool IsNightSpawnFinished() const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Spawn")
	void StopAll();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Spawn")
	void SettleCampDeaths();

protected:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	enum class EPackRole : uint8
	{
		Camp,
		Wave
	};

	struct FPackMember
	{
		TWeakObjectPtr<AASMonsterCharacter> Actor;
		FMassEntityHandle Entity;
		bool bDeathHandled = false;
	};

	struct FSpawnPack
	{
		TArray<FPackMember> Members;
	};

	/** 배열 항목 하나가 (구역, CampId) 하나에 대응하며 밤에도 예정 시각을 유지한다. */
	struct FCamp
	{
		TWeakObjectPtr<AASMapZone> Zone;
		int32 CampId = 0;
		FTransform Anchor;
		TArray<FASZoneCampRow> Rows;
		FSpawnPack Pack;
		float RespawnSeconds = 0.0f;
		double SpawnAt = 0.0;
		bool bDataWarningLogged = false;
	};

	void Activate();
	void GatherCamps();
	void SettleCampDeathsInternal(bool bNight);
	void SpawnDueCamps();
	void SpawnWaveTick();
	void StopWave();
	const FASMonsterSpawnGroupDataRow* FindSpawnGroup(int32 GroupIndex) const;
	FSpawnPack SpawnUnits(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units,
		const FTransform& Anchor, const FASZoneSpawnSettings& Settings,
		EPackRole Role, TArray<FVector>* BatchLocations = nullptr);
	/** 기준점 주변 NavMesh 위에서 이미 쓴 위치와 가장 멀리 떨어진 자리를 찾는다. 웨이브는 보이는 자리와 간격 미달을 버린다. */
	bool FindScatterLocation(const FTransform& Anchor, const FASZoneSpawnSettings& Settings, EPackRole Role,
		const TArray<FVector>& UsedLocations, const UNavigationSystemV1* NavSys, FVector& OutLocation);
	void SpawnActorUnit(TSubclassOf<AASMonsterCharacter> MonsterClass, const FTransform& Transform,
		const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack);
	void SpawnMassUnits(UMassEntityConfigAsset& Config, TConstArrayView<FTransform> Transforms,
		const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack);
	void AddPackMember(FSpawnPack& Pack, AASMonsterCharacter* Actor, FMassEntityHandle Entity) const;
	bool GetAliveMemberLocation(const FPackMember& Member, FVector& Out) const;
	bool IsMassDeathPending(const FPackMember& Member) const;
	bool HasLivingMembers(const FSpawnPack& Pack) const;
	bool IsDay() const;
	bool IsNight() const;
	bool IsSeen(const FVector& Location) const;
	/** 몬스터 클래스나 Mass 설정을 실제로 불러올 수 있는지 확인한다. */
	bool IsUnitSpawnable(const FASMonsterSpawnGroupUnitEntry& Unit) const;
	bool GetZoneDanger(FName ZoneId, int32& OutDanger) const;
	TArray<FVector> GetLivingPlayerLocations() const;

	UPROPERTY(Transient)
	TObjectPtr<UASSpawnDefinition> SpawnDefinition;

	UPROPERTY(Transient)
	TObjectPtr<UASMapDefinition> MapDefinition;

	bool bActivationAttempted = false;
	bool bRunning = false;
	FRandomStream Random;
	FTimerHandle WaveSpawnTimer;
	/** 행의 총량과 구성 비율을 보존하며 소진할 때마다 다시 섞는 순환 목록. */
	TArray<FASMonsterSpawnGroupUnitEntry> WaveUnits;
	int32 WaveUnitIndex = 0;
	int32 WaveReleaseCount = 0;
	int32 WaveRoundsRemaining = 0;
	int32 WavePendingRounds = 0;
	/** 밤 시작 시 GameState->PlayerArray.Num(): 생존 여부와 무관한 접속 인원. */
	int32 WavePlayerCount = 0;
	/** (구역, 원본 지점 인덱스)별 소수 잔량과 배치에 실패한 정수 수량. */
	TMap<TWeakObjectPtr<AASMapZone>, TMap<int32, double>> WavePointAccumulators;
	FSpawnPack WavePack;
	TArray<FCamp> Camps;
};
