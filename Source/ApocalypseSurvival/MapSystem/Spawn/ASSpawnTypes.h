#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "Engine/DataTable.h"
#include "ASSpawnTypes.generated.h"

struct FRandomStream;
struct FASZoneChestPointEntry;

/** 구역별 캠프 후보. 같은 CampId의 행을 현재 위험도로 필터링한 뒤 가중 추첨한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneCampRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 CampId = 1;

	/** 이 행으로 생성한 캠프가 전멸한 뒤 재생성까지 걸리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "s"))
	float RespawnSeconds = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MinDanger = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MaxDanger = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	float Weight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	TArray<FASMonsterSpawnGroupUnitEntry> Units;
};

/** 같은 GroupId의 행을 현재 위험도로 거른 뒤, 가중 추첨한 한 행으로 개수를 정하고 상자마다 행을 가중 추첨한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneChestRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 GroupId = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MinDanger = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MaxDanger = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	float Weight = 1.0f;

	/** 상자 등급·클래스·내용물 프리셋. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (RowType = "/Script/ApocalypseSurvival.ASLootChestPresetRow"))
	FDataTableRowHandle LootPreset;

	/** 개수 결정에 이 행이 뽑혔을 때 그룹의 최소 상자 수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 MinCount = 1;

	/** 개수 결정에 이 행이 뽑혔을 때 그룹의 최대 상자 수. 실제 개수는 그룹 지점 수를 넘지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 MaxCount = 1;
};

/** 현재 날짜 이하의 가장 큰 Day 행을 사용하며 마지막 행은 이후에도 적용한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneNightWaveRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 Day = 1;

	/** 그날 밤의 전체 몬스터. 웨이브는 지점 주변에 흩어 배치하므로 LocalOffsets는 쓰지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	TArray<FASMonsterSpawnGroupUnitEntry> Units;

	/** 밤 시작부터 첫 회차까지 기다리는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "s"))
	float FirstSpawnDelay = 10.0f;

	/** 이 간격마다 내보낸다. 회차 수는 밤 길이에서 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0.1", Units = "s"))
	float IntervalSeconds = 20.0f;
};

namespace ASSpawnRules
{
	/** 그룹에서 같은 행을 뽑은 상자들의 배치 계획. 한 그룹에 여러 배치가 있을 수 있으며 Row는 입력 배열을 가리킨다. */
	struct FASZoneChestPlacement
	{
		const FASZoneChestRow* Row = nullptr;
		TArray<FTransform> Transforms;
	};

	APOCALYPSESURVIVAL_API TArray<FASZoneChestPlacement> PlanZoneChests(TConstArrayView<FASZoneChestRow> Rows,
		TConstArrayView<FASZoneChestPointEntry> Points, int32 Danger, FRandomStream& Random);

	/** 행이 있는 그룹에 지점이 하나라도 있으면 true. 없으면 그 구역은 상자를 깔 수 없다. */
	APOCALYPSESURVIVAL_API bool HasPlaceableChestGroup(TConstArrayView<FASZoneChestRow> Rows,
		TConstArrayView<FASZoneChestPointEntry> Points);

	APOCALYPSESURVIVAL_API bool IsDangerInRange(int32 Danger, int32 Min, int32 Max);
	/** 위험도 필터링을 마친 후보들에서 가중치로 선택한다. 양수 가중치가 없으면 INDEX_NONE. */
	APOCALYPSESURVIVAL_API int32 PickWeightedIndex(TConstArrayView<float> Weights, FRandomStream& Random);
	/** 마감 시각까지 들어가는 예정 회차 수. 최소 한 회차의 몫을 배정한다. */
	APOCALYPSESURVIVAL_API int32 CountWaveRounds(float NightDuration, float StopBeforeEnd, float FirstDelay, float Interval);
	/** 시야 밖이며 플레이어 원 안에 있는 지점의 원본 인덱스를 한 번씩 반환한다. OutCoverage에는 각 후보를 덮는 원의 수를 같은 순서로 담는다. */
	APOCALYPSESURVIVAL_API TArray<int32> CollectNightCandidatePoints(TConstArrayView<FTransform> Points,
		TConstArrayView<FVector> Players, float Radius, TFunctionRef<bool(const FVector&)> IsSeen, TArray<int32>* OutCoverage = nullptr);
	/** 한 회차의 지점별 몫. 밤 시작 시 접속 인원 배율과 지점의 위험도 배율, 겹침 가중치를 곱한다. */
	APOCALYPSESURVIVAL_API double GetNightPointQuota(int32 Total, double PlayerMultiplier,
		int32 CandidateCount, int32 ReleaseCount, float DangerMultiplier, float OverlapWeight = 1.0f);
	/** 누적 몫에서 지금 내보낼 정수 마릿수. 0.1을 열 번 더한 0.9999…처럼 반복 덧셈 오차로 한 마리를 잃지 않게 보정한다. */
	APOCALYPSESURVIVAL_API int32 WholeUnitsDue(double Accumulator);
	/** 지정 수량을 누적 몫이 큰 지점부터 한 마리씩 배정한다. 동률이면 앞쪽 지점을 쓴다. */
	APOCALYPSESURVIVAL_API TArray<int32> AllocateWholeUnits(TConstArrayView<double> Accumulators, int32 UnitCount);
	/**
	 * 예정 시각 SpawnAt의 캠프가 실제로 나올 시각. 캠프는 낮에만 생성되므로 예정 시각이 밤이면 그 밤이 끝나는 시각이다.
	 * PhaseEnd는 지금 단계(bDay)가 끝나는 시각이고, 이후 단계는 주어진 낮/밤 길이로 이어진다고 본다.
	 */
	APOCALYPSESURVIVAL_API double EstimateCampRespawnTime(double SpawnAt, double Now, bool bDay, double PhaseEnd,
		double DayDuration, double NightDuration);
}
