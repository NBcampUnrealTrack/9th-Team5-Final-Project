#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ASZoneDangerSchedule.generated.h"

/**
 * N일차 규칙은 N-1일차 밤 시작에 생존 플레이어와 캠프 정리 비율에 따른 가중치로 위험도 상승·유지·하강을 추첨한다.
 * 추첨 결과는 N일차 낮 시작에 적용한다.
 * 직전 밤을 처리하지 않았다면 낮 시작에 추첨해 적용한다.
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZoneDangerScheduleRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 이 날짜부터 다음 행의 날짜 전까지 적용한다. 마지막 행은 이후에도 계속 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "1"))
	int32 Day = 1;

	/** 위험도 상승 기본 가중치. 캠프 정리 비율이 높을수록 줄어든다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	float RiseWeight = 0.8f;

	/** 위험도 유지 가중치. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	float StayWeight = 0.15f;

	/** 캠프를 모두 정리했을 때의 하강 가중치. 캠프 정리 비율에 비례한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	float MaxDropWeight = 0.7f;

	/** 생존 플레이어가 있는 구역의 상승 가중치 배율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger Schedule", meta = (ClampMin = "0"))
	float PlayerZoneRiseMultiplier = 1.5f;
};
