#pragma once

#include "CoreMinimal.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "MapSystem/Spawn/ASSpawnPointTypes.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"
#include "Mass/EntityHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASZoneSpawnSubsystem.generated.h"

class AASGameMode;
class AASMapZone;
class AASMonsterCharacter;
struct FStreamableHandle;
class UASMapDefinition;
class UASSpawnDefinition;
class UASVisionSourceComponent;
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

	/** 직전 호출 이후 구역별 낮 캠프 정리 비율(0~1, 그 기간에 구역에 있던 캠프 기준)을 반환하고 집계를 비운다. 위험도 추첨 직전에 부른다. */
	TMap<FName, float> ConsumeCampClearRatios();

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
		bool bCountedInWave = false;
		bool bFromCamp = false;
	};

	struct FSpawnPack
	{
		TArray<FPackMember> Members;
	};

	enum class ECampState : uint8
	{
		RespawnPending,
		Ready,
		Awakened,
		Defeated
	};

	enum class ECampPresence : uint8
	{
		Virtual,
		Materialized
	};

	/** 배열 항목 하나가 (구역, CampId) 하나에 대응하며 밤에도 예정 시각을 유지한다. */
	struct FCamp
	{
		TWeakObjectPtr<AASMapZone> Zone;
		int32 CampId = 0;
		FTransform Anchor;
		TArray<FASZoneCampRow> Rows;
		FSpawnPack Pack;
		int32 SelectedRowIndex = INDEX_NONE;
		ECampState State = ECampState::RespawnPending;
		ECampPresence Presence = ECampPresence::Virtual;
		float RespawnSeconds = 0.0f;
		double SpawnAt = 0.0;
		double UnobservedSince = -1.0;
		bool bDataWarningLogged = false;
		/** 밤에 깨어난 캠프는 다시 생성될 때까지 위험도 하강 집계에서 뺀다. */
		bool bChasedAtNight = false;
		/** 직전 위험도 추첨 이후 낮에 정리한 캠프. 재등장이나 배치 실패와 관계없이 분모에 넣는다. */
		bool bWipedSinceDraw = false;
	};

	struct FCampObserver
	{
		FVector Location;
		double MaterializeRadius;
		double VirtualizeRadius;
	};

	struct FCampSpawnCandidate
	{
		int32 CampIndex;
		double DistanceSquared;
	};

	struct FCandidate
	{
		AASMapZone* Zone;
		int32 PointIndex;
		FTransform Transform;
		int32 Coverage = 1;
		double DistanceSquared = 0.0;
	};

	void Activate();
	void GatherCamps();
	void SettleCampDeathsInternal(bool bNight);
	void ResetCampsAfterNight();
	void SpawnDueCamps();
	void UpdateCampPresence();
	void MaterializeCamp(FCamp& Camp, const AASMapZone& Zone, double Now);
	bool VirtualizeCamp(FCamp& Camp);
	void DestroyCampMembers(TConstArrayView<FPackMember> Members);
	bool CanVirtualizeCamp(const FCamp& Camp) const;
	TArray<FCampObserver> GetCampObservers() const;
	double GetCampMaterializeRadius(const UASVisionSourceComponent* Source = nullptr) const;
	double GetCampVirtualizeRadius(double MaterializeRadius) const;
	static double GetCampCandidateDistanceSquared(const FCamp& Camp, TConstArrayView<FCampObserver> Observers);
	void CheckCampWake();
	void WakeCamp(FCamp& Camp);
	void ReportCampWaveSpawned(AASGameMode& GameMode, int32 Count);
	/** 캠프별 위치와 재등장 예상 시각(밤 대기 포함)을 MapState에 기록해 클라이언트 맵에 복제한다. */
	void PublishCampMarkers();
	/** 기존 몬스터를 밤 웨이브로 이월하고 Mass 행동을 전환한다. */
	void CarryOverExistingMonsters();
	/** 모든 밤 웨이브 몬스터 에셋을 매치 시작에 비동기로 불러와 밤 시작의 동기 로드 끊김을 막는다. */
	void PreloadNightWaves();
	/** 밤 웨이브 행에서 생성 가능한 유닛 목록을 구성한다. */
	void BuildWaveUnits(const FASZoneNightWaveRow& Wave);
	void SpawnWaveTick();
	void FlushWave(bool bNightEnding);
	void FinishWaveTick();
	void FinishWave(bool bNightEnding);
	TArray<FCandidate> CollectWaveCandidates(TConstArrayView<FVector> Players) const;
	TArray<FCandidate> CollectFallbackWaveCandidates(TConstArrayView<FVector> Players) const;
	/** 지점별 누적 몫을 갱신하고 후보와 배치할 밤 웨이브 항목 수를 반환한다. */
	TArray<int32> ComputeWaveQuotas(TConstArrayView<FCandidate> Candidates, TArray<FCandidate>& QuotaCandidates, bool bFlush);
	int32 SpawnWaveQuotas(TConstArrayView<FCandidate> Candidates, TConstArrayView<int32> DueCounts,
		TArray<FASMonsterSpawnGroupUnitEntry>* DeferredUnits = nullptr);
	/** 배치에 성공한 웨이브 항목 수를 반환하고 실제 생성 개체 수를 OutSpawnedEntities에 더한다. */
	int32 SpawnWaveUnitsAtPoint(const FCandidate& Candidate, int32 Due, TArray<FVector>& UsedLocations,
		int32& OutSpawnedEntities, TArray<FASMonsterSpawnGroupUnitEntry>* DeferredUnits);
	/** 연속된 동일 Mass 유닛을 한 지점에서 생성한다. 생성 요청이 실패하면 개별 경로로 재시도할 수 있게 복원한다. */
	bool TrySpawnWaveMassBatch(const FASMonsterSpawnGroupUnitEntry& Unit, int32 Count, const FCandidate& Candidate,
		TArray<FVector>& UsedLocations, FSpawnPack& Pack);
	void StopWave();
	FSpawnPack SpawnUnits(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units,
		const FTransform& Anchor, const FASZoneSpawnSettings& Settings,
		EPackRole Role, TArray<FVector>* BatchLocations = nullptr);
	/** 내비게이션에 투영된 고정 위치를 예약해 다른 유닛의 산개가 피하게 한다. 투영에 실패한 슬롯은 원래 위치만 기록한다. */
	void ReserveFixedLocations(const FASMonsterSpawnGroupUnitEntry& Unit, const FTransform& Anchor,
		const UNavigationSystemV1* NavSys, TMap<int32, FVector>& FixedLocations, TMap<int32, FVector>& UnprojectedLocations,
		TArray<FVector>& UsedLocations);
	/** 기준점 주변 NavMesh 위에서 이미 쓴 위치와 가장 멀리 떨어진 자리를 찾는다. 웨이브는 보이는 자리와 간격 미달을 버린다. */
	bool FindScatterLocation(const FTransform& Anchor, const FASZoneSpawnSettings& Settings, EPackRole Role,
		const TArray<FVector>& UsedLocations, const UNavigationSystemV1* NavSys, FVector& OutLocation);
	void SpawnActorUnit(TSubclassOf<AASMonsterCharacter> MonsterClass, const FTransform& Transform,
		const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack);
	void SpawnMassUnits(UMassEntityConfigAsset& Config, TConstArrayView<FTransform> Transforms,
		const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack);
	void AddPackMember(FSpawnPack& Pack, AASMonsterCharacter* Actor, FMassEntityHandle Entity) const;
	bool IsMemberAlive(const FPackMember& Member) const;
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
	bool bWasNight = false;
	/** 캠프 전멸·재등장·단계 변경 뒤 다음 Tick에서 캠프 상태를 다시 기록한다. */
	bool bCampMarkersDirty = false;
	FRandomStream Random;
	FTimerHandle WaveSpawnTimer;
	FTimerHandle WaveDeadlineTimer;
	FTimerHandle CampWakeTimer;
	double WaveDeadlineWorldTime = -1.0;
	double CampWakeDeadlineWorldTime = -1.0;
	/** 밤 웨이브 에셋을 매치 동안 붙잡아 두는 비동기 로드 핸들. */
	TSharedPtr<FStreamableHandle> WavePreloadHandle;
	/** 행의 총량과 구성 비율을 보존하며 소진할 때마다 다시 섞는 순환 목록. */
	TArray<FASMonsterSpawnGroupUnitEntry> WaveUnits;
	int32 WaveUnitIndex = 0;
	int32 WaveReleaseCount = 0;
	int32 WaveRoundsRemaining = 0;
	int32 WavePendingRounds = 0;
	/** 밤 시작 시 GameState->PlayerArray.Num(): 생존 여부와 무관한 접속 인원. */
	int32 WavePlayerCount = 0;
	/** 배치에 성공한 단일 개체 또는 무리를 한 항목씩 뺀 웨이브 전체 잔량. */
	double WaveQuotaRemaining = 0.0;
	/** 배치 지점 선택에 쓰는 (구역, 원본 지점 인덱스)별 누적 몫. */
	TMap<TWeakObjectPtr<AASMapZone>, TMap<int32, double>> WavePointAccumulators;
	FSpawnPack WavePack;
	TArray<FCamp> Camps;
	TArray<FCampSpawnCandidate> PendingCampMaterializations;
	double NextCampObserverCheckAt = -1.0;
	uint64 CampDayStartFrame = MAX_uint64;
	uint64 LastCampMaterializationFrame = MAX_uint64;
	TMap<FName, int32> ZoneCampWipes;
};
