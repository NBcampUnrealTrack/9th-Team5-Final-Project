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

	/** 테이블 형식과 값 범위를 검사한다. 오류가 없으면 true. */
	bool ValidateDefinition(TArray<FString>& OutErrors) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
