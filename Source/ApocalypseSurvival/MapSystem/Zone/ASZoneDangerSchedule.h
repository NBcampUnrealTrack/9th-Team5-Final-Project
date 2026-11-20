#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ASZoneDangerSchedule.generated.h"

/**
 * N일차 규칙은 N-1일차 밤 시작에 그때의 생존 플레이어 위치로 추첨하고 N일차 낮 시작에 적용한다.
 * 직전 밤을 처리하지 않았다면 낮 시작에 추첨해 적용한다.
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneDangerScheduleRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 이 날짜부터 다음 행의 날짜 전까지 적용한다. 마지막 행은 이후에도 계속 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "1"))
	int32 Day = 1;

	/** 밤 시작 추첨에서 뽑을 최대 구역 수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	int32 MaxRaisedZonesDay = 1;

	/** 밤 시작 추첨 시점에 생존 플레이어가 없는 구역의 위험도 증가 확률. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0", ClampMax = "1"))
	float BaseChance = 0.6f;

	/** 밤 시작 추첨 시점에 생존 플레이어가 있는 구역의 위험도 증가 확률. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0", ClampMax = "1"))
	float PlayerZoneChance = 0.8f;
};
