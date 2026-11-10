#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ASZoneDangerSchedule.generated.h"

/** 밤이 끝난 뒤 낮 시작(2일차부터)에 적용할 날짜별 위험도 증가 한도와 플레이어 존재에 따른 추첨 확률. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneDangerScheduleRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 이 날짜부터 다음 행의 날짜 전까지 적용한다. 마지막 행은 이후에도 계속 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "1"))
	int32 Day = 1;

	/** 밤이 끝나고 낮이 시작될 때(2일차부터) 위험도를 올릴 수 있는 최대 구역 수 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	int32 MaxRaisedZonesDay = 1;

	/** 시작 시점에 생존 플레이어가 없는 구역의 위험도 증가 확률. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0", ClampMax = "1"))
	float BaseChance = 0.6f;

	/** 시작 시점에 생존 플레이어가 있는 구역의 위험도 증가 확률. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0", ClampMax = "1"))
	float PlayerZoneChance = 0.8f;
};
