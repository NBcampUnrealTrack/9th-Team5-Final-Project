#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "Engine/DataTable.h"
#include "ASSpawnTypes.generated.h"

struct FRandomStream;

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

/** 밤 웨이브에 포함할 그룹과 반복 횟수. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneNightWaveGroup
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 MonsterGroupIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 RepeatCount = 1;
};

/** 현재 날짜 이하의 가장 큰 Day 행을 사용하며 마지막 행은 이후에도 적용한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneNightWaveRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 Day = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	TArray<FASZoneNightWaveGroup> MonsterGroups;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "s"))
	float FirstSpawnDelay = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0.1", Units = "s"))
	float IntervalSeconds = 20.0f;

	/** 회차 수. 첫 지연 후 일정 간격으로 이 횟수만큼 몫을 배정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", DisplayName = "회차 수"))
	int32 ReleaseCount = 4;
};

namespace ASSpawnRules
{
	APOCALYPSESURVIVAL_API bool IsDangerInRange(int32 Danger, int32 Min, int32 Max);
	/** 위험도 필터링을 마친 후보들에서 가중치로 선택한다. 양수 가중치가 없으면 INDEX_NONE. */
	APOCALYPSESURVIVAL_API int32 PickWeightedIndex(TConstArrayView<float> Weights, FRandomStream& Random);
	/** 시야 밖이며 플레이어 원 안에 있는 지점의 원본 인덱스를 항목당 한 번만 반환한다. */
	APOCALYPSESURVIVAL_API TArray<int32> CollectNightCandidatePoints(TConstArrayView<FTransform> Points,
		TConstArrayView<FVector> Players, float Radius, TFunctionRef<bool(const FVector&)> IsSeen);
	/** 한 회차의 지점별 몫. 플레이어 수는 밤 시작 시 PlayerArray의 접속 인원이다. */
	APOCALYPSESURVIVAL_API double GetNightPointQuota(int32 Total, int32 PlayerCount,
		int32 CandidateCount, int32 ReleaseCount, float DangerMultiplier);
	/** 누적 몫에서 지금 내보낼 정수 마릿수. 0.1을 열 번 더한 0.9999…처럼 반복 덧셈 오차로 한 마리를 잃지 않게 보정한다. */
	APOCALYPSESURVIVAL_API int32 WholeUnitsDue(double Accumulator);
}
