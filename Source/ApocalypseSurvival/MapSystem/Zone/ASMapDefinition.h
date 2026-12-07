#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "MapSystem/Zone/ASZoneDangerSchedule.h"
#include "UObject/SoftObjectPtr.h"
#include "ASMapDefinition.generated.h"

class UMaterialInterface;
class UTexture2D;
class UASMapSidePanelWidget;
class UASPingWheelWidget;
class UASPingWorldWidget;
class UASRadiationGaugeWidget;
class UASSpawnDefinition;
class UASVisionDefinition;
class UASZoneEffectDefinition;
class UASZoneEffectHudWidget;
class USoundBase;

/** 위험도 한 단계의 표시 색과 밤 웨이브 배율. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASDangerLevelSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger")
	FLinearColor Color = FLinearColor::White;

	/** 밤 웨이브 지점별 몫에 곱한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger", meta = (ClampMin = "0"))
	float NightSpawnMultiplier = 1.0f;
};

/** 이웃한 두 구역 사이를 걸어서 오갈 수 있는 곳. 맵 위젯은 이 원 안에서 두 구역이 맞닿은 경계를 실선 대신 둥근 점으로 그린다. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASZonePassage
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Passage")
	FName ZoneA;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Passage")
	FName ZoneB;

	/** 통로 가운데(월드 XY). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Passage", meta = (Units = "cm"))
	FVector2D Center = FVector2D::ZeroVector;

	/** 이 반지름 안에 든 두 구역 공유 경계를 점으로 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Passage", meta = (ClampMin = "0", Units = "cm"))
	float Radius = 0.0f;
};

/** 맵 공통 규칙과 표시 리소스. 구역별 데이터는 레벨 액터에 둔다. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASMapDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UASMapDefinition();

	/** 비워 두면 새 구역 스폰 시스템을 사용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Spawn")
	TObjectPtr<UASSpawnDefinition> SpawnDefinition;

	/** 비워 두면 시야와 안개를 사용하지 않는다. 레벨에 배치한 안개 매니저가 자기 정의를 가지면 그 정의를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Vision")
	TObjectPtr<UASVisionDefinition> VisionDefinition;

	/** 비워 두면 구역 효과를 사용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Zone Effects")
	TObjectPtr<UASZoneEffectDefinition> ZoneEffectDefinition;

	/**
	 * 날짜별 위험도 증가 한도(밤이 끝난 뒤 낮 시작, 2일차부터)와 플레이어 존재 확률 규칙. 행 이름 대신 Day로 조회한다.
	 * 현재 날짜 이하의 가장 큰 Day 행을 사용하므로 Day 1 행 하나면 모든 날짜에 적용된다.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Rules", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneDangerScheduleRow"))
	TObjectPtr<UDataTable> DangerScheduleTable;

	/** 요청 날짜 이하에서 가장 큰 Day의 행. 마지막 행은 이후 날짜에도 재사용한다. */
	const FASZoneDangerScheduleRow* FindDangerScheduleRow(int32 Day) const;

	/**
	 * 맵 위젯과 전장의 안개가 공유하는 월드 XY 사각형. 안개 텍스처도 이 영역을 덮는다.
	 * 맵 U는 월드 +Y 방향, 맵 V는 월드 -X 방향으로 증가한다 (맵 위쪽은 +X).
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation", meta = (Units = "cm"))
	FVector2D MapWorldMin = FVector2D(-10000.0, -10000.0);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation", meta = (Units = "cm"))
	FVector2D MapWorldMax = FVector2D(10000.0, 10000.0);

	/** 맵 위젯에서 구역 아래에 그리는 선택적 탑다운 이미지. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TObjectPtr<UTexture2D> MapTexture;

	/** 미니맵에서만 MapTexture 대신 쓰는 선택적 이미지(갈 수 있는 곳만 밝게 그린 그림 등). MapTexture와 같은 영역·방향이어야 한다. 비우면 MapTexture를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TObjectPtr<UTexture2D> MinimapTexture;

	/** 구역 사이 통로. 맵 위젯이 이 자리의 구역 경계선을 둥근 점으로 그려 오갈 수 있는 곳을 보여 준다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Presentation")
	TArray<FASZonePassage> ZonePassages;

	/** 미니맵 아래 구역 효과 HUD. 비우면 네이티브 클래스를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftClassPtr<UASZoneEffectHudWidget> ZoneHudWidgetClass;

	/** 구역 효과 HUD 아래 방사능 게이지. 비우면 표시하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftClassPtr<UASRadiationGaugeWidget> RadiationGaugeWidgetClass;

	/** 확장 맵 왼쪽 패널. 비우면 패널을 띄우지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftClassPtr<UASMapSidePanelWidget> MapSidePanelWidgetClass;

	/** 모든 핑에 쓰는 소리. 거리와 관계없이 방향만 들리게 재생한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ping")
	TSoftObjectPtr<USoundBase> PingSound;

	/** 핑 종류 휠. 비우면 휠 없이 기본 핑을 보낸다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftClassPtr<UASPingWheelWidget> PingWheelWidgetClass;

	/** 월드 핑 표시. 비우면 네이티브 클래스를 쓴다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftClassPtr<UASPingWorldWidget> PingWorldWidgetClass;

	/** 핑 아래 지면에 그리는 링 머티리얼. 비우면 그리지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI")
	TSoftObjectPtr<UMaterialInterface> PingGroundMaterial = TSoftObjectPtr<UMaterialInterface>(
		FSoftObjectPath(TEXT("/Game/ApocalypseSurvival/MapSystem/Effects/M_PingGroundRing.M_PingGroundRing")));

	/** 지면 링의 반지름. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI", meta = (ClampMin = "10", Units = "cm"))
	float PingGroundRadius = 50.f;

	/** 지면 링을 핑 위치보다 띄우는 높이. 풀이나 지형 굴곡에 묻히지 않게 한다. 화면 핑의 지면 점도 이 높이에 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI", meta = (ClampMin = "0", Units = "cm"))
	float PingGroundHeight = 20.f;

	/** 인덱스 0은 위험도 1이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Danger", meta = (EditFixedSize))
	TArray<FASDangerLevelSettings> DangerLevels;

	/** 접속 인원별 위험도 상승 가중치 배율. 인덱스 0은 1명이며, 인원이 배열 길이를 넘으면 마지막 값을 쓴다. 비우면 1을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger", meta = (ClampMin = "0"))
	TArray<float> DangerRisePlayerCountMultipliers;

	/** 접속 인원별 위험도 유지 가중치 배율. 인덱스 0은 1명이며, 인원이 배열 길이를 넘으면 마지막 값을 쓴다. 비우면 1을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Danger", meta = (ClampMin = "0"))
	TArray<float> DangerStayPlayerCountMultipliers;

	/**
	 * 공통 규칙과 표시 설정의 값 범위를 검사한다.
	 * @return 오류가 없으면 true.
	 */
	bool ValidateDefinition(TArray<FString>& OutErrors) const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FLinearColor GetDangerColor(int32 DangerLevel) const;

	/** 범위 밖의 위험도는 0을 반환해 스폰하지 않는다. */
	float GetNightSpawnMultiplier(int32 DangerLevel) const;

	float GetDangerRisePlayerMultiplier(int32 PlayerCount) const;
	float GetDangerStayPlayerMultiplier(int32 PlayerCount) const;

	/** 월드 위치를 [0,1] 맵 UV로 변환한다. 범위 밖의 값은 [0,1] 밖에 놓인다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FVector2D WorldToMapUV(const FVector& WorldLocation) const;

	FVector2D GetMapWorldSize() const { return (MapWorldMax - MapWorldMin).ComponentMax(FVector2D(1.0, 1.0)); }

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
