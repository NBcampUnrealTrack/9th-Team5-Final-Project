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

	/** 행 이름 대신 GroupIndex로 그룹 구성을 찾는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASMonsterSpawnGroupDataRow"))
	TObjectPtr<UDataTable> MonsterSpawnGroupTable;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0", Units = "cm"))
	float NightCircleRadius = 6000.0f;

	/** 위험도 1~5에 대응하는 배율. 정확히 다섯 개의 유한한 음이 아닌 값이어야 한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, EditFixedSize, Category = "Night", meta = (ClampMin = "0"))
	TArray<float> DangerMultipliers = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };

	/** 테이블 형식, 참조 그룹과 값 범위를 검사한다. 오류가 없으면 true. */
	bool Validate(TArray<FString>& OutErrors) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
