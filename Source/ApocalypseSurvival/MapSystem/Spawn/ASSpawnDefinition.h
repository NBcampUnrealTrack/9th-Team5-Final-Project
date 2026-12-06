#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASSpawnDefinition.generated.h"

class UDataTable;

/** 밤 웨이브의 전역 테이블과 플레이어 주변 후보 탐색 반경. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSpawnDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneNightWaveRow"))
	TObjectPtr<UDataTable> NightWaveTable;

	/** 밤 웨이브 후보를 고르는 생존 플레이어 주변 반경. 이 원 안이면서 어느 팀 시야에도 보이지 않는 스폰 지점만 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0", Units = "cm"))
	float NightCircleRadius = 6000.0f;

	/** 밤이 이만큼 남은 뒤에는 웨이브를 내보내지 않는다. 그 전에 그날 목표 수를 모두 내보낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0", Units = "s"))
	float NightSpawnStopBeforeEndSeconds = 30.0f;

	/** 깨어난 캠프가 낮 시작 후 다시 나타나기까지 걸리는 시간. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0", Units = "s"))
	float AwakenedCampRespawnSeconds = 50.0f;

	/** 플레이어가 실체화 반경을 벗어난 뒤 캠프를 가상화하기까지 기다리는 시간. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Camp", meta = (ClampMin = "0", Units = "s"))
	float VirtualizeDelay = 10.0f;

	/**
	 * 밤 웨이브 인원 배율. i번째 값은 접속 인원 i+1명일 때 테이블 수량에 곱한다. 지점마다 위험도 배율과 겹침 가중치도 곱한다.
	 * 인원이 표보다 많으면 마지막 값을 인원 비율로 늘리고, 비어 있으면 인원 수를 그대로 쓴다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0"))
	TArray<float> NightPlayerCountMultipliers = { 1.0f, 1.67f, 2.33f, 3.0f };

	float GetNightPlayerMultiplier(int32 PlayerCount) const;

	/**
	 * 밤 웨이브 겹침 가중치. i번째 값은 생존 플레이어 i+1명의 원이 함께 덮는 스폰 지점의 몫에 곱한다.
	 * 줄어든 몫은 다른 지점에 다시 나누지 않으므로 모여 있을수록 덜 나오고 흩어질수록 더 나온다.
	 * 덮는 인원이 표보다 많으면 마지막 값을 쓰고, 비어 있으면 1이다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0"))
	TArray<float> NightOverlapWeights = { 1.0f, 0.81f, 0.73f, 0.67f };

	float GetNightOverlapWeight(int32 Coverage) const;

	/** 테이블 형식과 값 범위를 검사한다. 오류가 없으면 true. */
	bool ValidateDefinition(TArray<FString>& OutErrors) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
