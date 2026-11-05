#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Engine/DataTable.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "ASSpawnTypes.generated.h"

struct FRandomStream;

/** 같은 CampId를 가진 지점들이 하나의 캠프를 이룬다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneCampPoint
{
	GENERATED_BODY()

	/** 구역 액터 기준 상대 변환. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (MakeEditWidget))
	FTransform Transform = FTransform::Identity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 CampId = 1;
};

/** 구역 안에서 공유하는 분산 배치와 낮 몬스터 귀환 설정. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneSpawnSettings
{
	GENERATED_BODY()

	FASZoneSpawnSettings();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "cm"))
	float ScatterRadius = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "cm"))
	float MinSpawnSpacing = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	FASMassMonsterHomeSettings Home;
};

/** 낮 일반 지점의 몬스터 그룹 후보. ZoneId가 None이면 모든 구역에 적용한다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneMonsterSpawnRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	FName ZoneId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 MonsterGroupIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MinDanger = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MaxDanger = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	float Weight = 1.0f;
};

/** 캠프가 위험도에 따라 선택할 몬스터 그룹 후보. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneCampCandidate
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	int32 MonsterGroupIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MinDanger = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1", ClampMax = "5"))
	int32 MaxDanger = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0"))
	float Weight = 1.0f;
};

/** 캠프 번호별 생성 지연과 재생성 주기. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneCampRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "1"))
	int32 CampId = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "s"))
	float FirstSpawnDelay = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0", Units = "s"))
	float RespawnSeconds = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn")
	TArray<FASZoneCampCandidate> Candidates;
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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (ClampMin = "0.1", ClampMax = "100", Units = "%"))
	float PercentPerInterval = 25.0f;
};

namespace ASSpawnRules
{
	APOCALYPSESURVIVAL_API bool IsDangerInRange(int32 Danger, int32 Min, int32 Max);
	APOCALYPSESURVIVAL_API bool IsZoneSpawnRowEligible(const FASZoneMonsterSpawnRow& Row, FName ZoneId, int32 Danger);
	/** 위험도 필터링을 마친 후보들에서 가중치로 선택한다. 양수 가중치가 없으면 INDEX_NONE. */
	APOCALYPSESURVIVAL_API int32 PickWeightedIndex(TConstArrayView<float> Weights, FRandomStream& Random);
	APOCALYPSESURVIVAL_API int32 GetNightChunkCount(int32 Total, float Percent);
	/** 배치하지 못한 수량을 다음 틱으로 넘기며 남은 수량까지만 누적한다. */
	APOCALYPSESURVIVAL_API int32 AccumulateNightDue(int32 Due, int32 Chunk, int32 Pending);
	/** 생성할 몬스터가 없으면 0을 반환한다. */
	APOCALYPSESURVIVAL_API float GetNightLastChunkTime(int32 Total, float Percent, float FirstDelay, float Interval);
}
