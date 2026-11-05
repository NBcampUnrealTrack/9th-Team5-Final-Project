#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASSpawnDefinition.generated.h"

class UDataTable;

/** 구역 스폰의 공통 제한과 낮·캠프·밤 웨이브 테이블. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASSpawnDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneMonsterSpawnRow"))
	TObjectPtr<UDataTable> ZoneMonsterSpawnTable;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneCampRow"))
	TObjectPtr<UDataTable> CampTable;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneNightWaveRow"))
	TObjectPtr<UDataTable> NightWaveTable;

	/** 행 이름 대신 GroupIndex로 그룹 구성을 찾는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASMonsterSpawnGroupDataRow"))
	TObjectPtr<UDataTable> MonsterSpawnGroupTable;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0", Units = "cm"))
	float DayCircleRadius = 4000.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0", Units = "s"))
	float DaySpawnInterval = 5.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "1"))
	int32 MaxSpawnPointsPerCycle = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0"))
	int32 MaxFieldMonstersPerPlayer = 15;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0"))
	int32 MaxFieldMonstersTotal = 60;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0", Units = "s"))
	float PointReuseCooldown = 60.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Day", meta = (ClampMin = "0", Units = "s"))
	float FieldDespawnDelay = 30.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Night", meta = (ClampMin = "0", Units = "cm"))
	float NightCircleRadius = 6000.0f;

	/** 테이블 형식, 참조 그룹과 값 범위를 검사한다. 오류가 없으면 true. */
	bool Validate(TArray<FString>& OutErrors) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
