#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Fonts/SlateFontInfo.h"
#include "Items/Data/ASItemTypes.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "Styling/SlateBrush.h"
#include "ASMapWidget.generated.h"

class AASMapZone;
class APlayerController;
class UASMapDefinition;
class UASMapStateComponent;
class UASMapViewModel;
class UASMapViewModelSubsystem;
class UASMapWorldSubsystem;
class UASMinimapFrameWidget;
class UASVisionWorldSubsystem;
class UASZoneEffectDefinition;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTexture2D;
struct FASZoneEventMapEntry;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EASMapWidgetMode : uint8
{
	/** 위젯 안에 전체 맵을 맞춘다. */
	Expanded,
	/** 로컬 플레이어를 중심으로 하는 정사각형 창. */
	Minimap
};

UENUM(BlueprintType)
enum class EASMapIconType : uint8
{
	Enemy,
	Elite,
	Objective,
	LootChest,
	MassEnemy,
	Camp,
	ClearedCamp,
	Quest,
	LocalPlayer,
	Ally,
	DeadPlayer,
	Boss,
	AlertCamp,
	LootChestOpened
};

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASMapMarkerStyle
{
	GENERATED_BODY()

	/** 비워 두면 기본 도형으로 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	FSlateBrush Icon;

	/** 픽셀 크기. 0이면 기본 크기를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map", meta = (ClampMin = "0.0"))
	float Size = 0.0f;

	/** 아이콘에 마커 색을 곱한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	bool bTintIcon = true;
};

/**
 * 최소 구성의 네이티브 맵. 공유 MapState에서 구역 위험도 색상과 위험도 배지가 붙은 라벨을 그린다.
 * 다음 낮 상승·하강 예고 구역은 깜빡인다. 플레이어는 링이 있는 원형 초상화(없으면 검은 원)로 표시한다.
 * 로컬 시야 방향, 사망 마커, 로컬 안개 텍스처, 현재 보이는 적과 목표물 (시야 대상),
 * 보이는 Mass 적과 루팅 상자, 캠프 재등장 링도 그린다.
 * 이 클래스로 Widget Blueprint를 만들고 크기를 지정한다. 자식 위젯은 필요하지 않다.
 * 미니맵은 마우스 휠로 확대·축소한다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMapWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASMapWidget(const FObjectInitializer& ObjectInitializer);
	virtual void SetVisibility(ESlateVisibility InVisibility) override;

	/** 마지막으로 그린 확장 맵에서 구역 위인지 확인한다. 구역 밖의 투명한 부분은 false다. */
	bool IsInsideExpandedMapContent(const FVector2D& Local) const;

	/** 확장 맵의 위젯 로컬 좌표를 월드 XY(Z=0)로 변환한다. 그리기 범위 안에서만 성공한다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	bool ExpandedLocalToWorld(FVector2D Local, FVector& OutWorld) const;

	/** 마지막으로 그린 미니맵 또는 확장 맵의 로컬 좌표를 월드 XY(Z=0)로 변환한다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	bool MapLocalToWorld(FVector2D Local, FVector& OutWorld) const;

	UFUNCTION(BlueprintPure, Category = "Map|Test")
	int32 GetDrawnPingCountForTest() const { return DrawnPingCount; }

	/** 마지막 그리기에서 찍은 통로 점 수. */
	UFUNCTION(BlueprintPure, Category = "Map|Test")
	int32 GetDrawnPassageDotCountForTest() const { return DrawnPassageDotCount; }

	/** 월드 위치를 현재 확장 맵의 위젯 로컬 좌표로 변환한다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	bool WorldToExpandedLocal(const FVector& World, FVector2D& OutLocal) const;

	/** 월드가 공유하는 마커 위치. 로컬 PIE 테스트가 리플렉션으로 확인한다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<FVector> GetMassEnemyMarkerLocations() const;

	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<FVector> GetLootChestMarkerLocations() const;

	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<FVector> GetQuestMarkerLocations() const;

	/** 발견한 캠프 위치. GetCampMarkerRespawnSeconds와 같은 순서다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<FVector> GetCampMarkerLocations() const;

	/** 캠프 위치와 같은 순서의 각성 상태. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "Map")
	TArray<bool> GetCampMarkerAwakened() const;

	/** 발견한 캠프의 남은 재등장 시간(초). 살아 있는 캠프는 음수다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<float> GetCampMarkerRespawnSeconds() const;

	/** 캠프 위치와 같은 순서의 재등장 진행률. 살아 있는 캠프는 -1이다. */
	UFUNCTION(BlueprintPure, Category = "Map")
	TArray<float> GetCampMarkerRespawnProgress() const;

	/** MinimapViewRadius를 MinimapZoomRadii의 다음 작은 값으로 옮기며, 한계에서는 false를 반환한다. */
	bool ZoomMinimapIn();

	/** MinimapViewRadius를 MinimapZoomRadii의 다음 큰 값으로 옮기며, 한계에서는 false를 반환한다. */
	bool ZoomMinimapOut();

	TSubclassOf<UASMinimapFrameWidget> GetMinimapFrameClass() const { return MinimapFrameClass; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	EASMapWidgetMode Mode = EASMapWidgetMode::Minimap;

	/** 카메라가 보는 방향을 맵 위쪽에 맞춘다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	bool bRotateWithCamera = true;

	/** 월드 단위로 나타낸 미니맵 창 너비의 절반. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map", meta = (ClampMin = "500.0", Units = "cm"))
	float MinimapViewRadius = 4000.0f;

	/** 마우스 휠로 전환할 미니맵 반경 단계. */
	UPROPERTY(EditAnywhere, Category = "Map", meta = (ClampMin = "500.0"))
	TArray<float> MinimapZoomRadii = { 2000.0f, 3000.0f, 4000.0f, 6000.0f, 8000.0f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	bool bShowFog = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	bool bShowZoneLabels = true;

	/** 로컬 카메라가 보는 범위의 외곽선을 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map")
	bool bShowCameraView = true;

	/** 카메라 시야 광선의 최대 투영 거리. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map", meta = (ClampMin = "0.0", Units = "cm"))
	float CameraViewMaxDistance = 20000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor CameraViewColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.85f);

	/** 0이면 카메라 시야 외곽선을 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float CameraViewThickness = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ZoneFillOpacity = 0.35f;

	/** 위험도별 채우기 불투명도(1부터). 비어 있거나 범위를 벗어나면 ZoneFillOpacity를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	TArray<float> ZoneFillOpacityByDanger = { 0.0f, 0.15f, 0.25f, 0.35f, 0.45f };

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	bool bShowZoneLabelPlates = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor ZoneLabelPlateColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.55f);

	/** 구역 경계선(위험도 색). 0이면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float ZoneBorderThickness = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float ZoneBorderOpacity = 0.9f;

	/** 구역 통로(맵 정의 ZonePassages) 자리에 찍는 둥근 점의 지름. 구역 경계선 굵기에 곱하며 0이면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float PassageDotScale = 1.0f;

	/** 통로 점 중심 사이 간격(점 지름의 배수, 화면 기준). 2이면 점 사이 빈칸이 점 지름과 같다. 통로 길이를 이 값에 가장 가깝게 나눠 고르게 놓는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "1.0"))
	float PassageDotSpacing = 2.2f;

	/** 다음 낮에 위험도가 오를 구역의 경계선 색. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor PendingRiseColor = FLinearColor(1.0f, 0.8f, 0.1f, 1.0f);

	/** 다음 낮 하강 예고 구역 테두리 색. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor PendingDropColor = FLinearColor(0.2f, 0.85f, 1.0f, 1.0f);

	/** 깜빡임 주기(초). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.1"))
	float PendingRisePulseSeconds = 1.2f;

	/** 다음 낮이 오기 전 이 시간(초) 동안만 깜빡인다. 그 전에는 고정 표시한다. 0이면 밤 내내 깜빡인다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", Units = "s"))
	float PendingRisePulseLastSeconds = 30.0f;

	/** 미니맵 위쪽에 현재 구역 이름과 위험도 배지를 보여 주는 머리 띠. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	bool bShowMinimapHeader = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor MinimapHeaderAccentColor = FLinearColor::Transparent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor BackgroundColor = FLinearColor(0.03f, 0.03f, 0.04f, 0.85f);

	/** 확장 맵에서 구역을 감싸는 범위의 여백이자 바깥 테두리의 너비. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", Units = "cm"))
	float ExpandedMapZonePadding = 1000.0f;

	/** 확장 맵의 구역 바깥 테두리 색. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor ExpandedMapOutlineColor = FLinearColor(0.02f, 0.02f, 0.025f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor LocalPlayerColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor AllyColor = FLinearColor(0.2f, 0.8f, 1.0f, 1.0f);

	/** 로컬 플레이어의 밤 스폰 반경 색. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor NightSpawnRingColor = FLinearColor(1.0f, 0.25f, 0.2f, 0.85f);

	/** 아군의 밤 스폰 반경 색. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor NightSpawnRingAllyColor = FLinearColor(1.0f, 0.25f, 0.2f, 0.45f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float NightSpawnRingThickness = 1.5f;

	/** 플레이어 초상화 지름(픽셀). 로컬과 아군이 같다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "4.0"))
	float PortraitSize = 33.0f;

	/** 0이면 링을 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float PortraitRingThickness = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor LocalFacingConeColor = FLinearColor(1.0f, 1.0f, 1.0f, 0.18f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float LocalFacingConeAngle = 70.0f;

	/** 시야 표시 길이(픽셀). 0이면 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float LocalFacingConeLength = 40.0f;

	/** 전파 방해 중인 아군의 잔상 링 두께. 0이면 기본 두께를 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float AllyRingThickness = 1.5f;

	/** 사망한 플레이어(본인 포함) 표시 색. 알파 0이면 숨긴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor DeadPlayerColor = FLinearColor(0.45f, 0.45f, 0.45f, 0.8f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor EnemyColor = FLinearColor(1.0f, 0.2f, 0.2f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor EliteColor = FLinearColor(0.85f, 0.2f, 1.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor BossColor = FLinearColor(1.0f, 0.25f, 0.1f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor ObjectiveColor = FLinearColor(1.0f, 0.85f, 0.2f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor InteractableColor = FLinearColor(0.6f, 1.0f, 0.6f, 1.0f);

	UPROPERTY(EditAnywhere, Category = "Map|Markers")
	TMap<EASLootRarity, FLinearColor> LootChestRarityColors;

	UPROPERTY(EditAnywhere, Category = "Map|Markers", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float OpenedLootChestOpacity = 0.5f;

	/** 발견한 캠프(몬스터가 있음). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor CampColor = FLinearColor(1.0f, 0.55f, 0.1f, 1.0f);

	/** 밤에 깨어나 추격 중인 캠프. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor AlertCampColor = FLinearColor(1.0f, 0.12f, 0.08f, 1.0f);

	/** 전멸해 재등장을 기다리는 캠프. 낮에는 재등장 진행률을 표시한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor ClearedCampColor = FLinearColor(0.55f, 0.55f, 0.55f, 0.9f);

	/** 0이면 캠프 재등장 링을 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float CampRingThickness = 2.0f;

	/** 남은 시간 숫자도 함께 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	bool bShowCampRespawnNumber = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	TMap<EASMapIconType, FASMapMarkerStyle> MarkerStyles;

	/** 핑 종류별 아이콘. 흰 실루엣을 글자색으로 틴트한다. 비우면 글자 기호로 그린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Ping")
	TMap<EASPingType, FSlateBrush> PingIcons;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor MarkerOutlineColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.85f);

	/** 0이면 마커 테두리를 그리지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "0.0"))
	float MarkerOutlineThickness = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "2.0"))
	float MarkerSize = 7.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "2.0"))
	float BossMarkerSize = 14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FLinearColor QuestMarkerColor = FLinearColor(1.0f, 0.85f, 0.0f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style", meta = (ClampMin = "2.0"))
	float QuestMarkerSize = 6.0f;

	/** 폰트 에셋을 비워 두면 엔진 기본 굵은 폰트를 Size 크기로 사용한다(크기도 0이면 11pt). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map|Style")
	FSlateFontInfo LabelFont;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event")
	TSoftObjectPtr<UMaterialInterface> ZoneEventPatternMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event", meta = (ClampMin = "0", ClampMax = "1"))
	float ZoneEventWarningOpacity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event", meta = (ClampMin = "0", Units = "Hz"))
	float ZoneEventWarningPulseHz = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event", meta = (ClampMin = "0"))
	float ZoneEventProgressHeight = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event", meta = (ClampMin = "0"))
	float ZoneEventProgressGap = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Zone Event")
	FLinearColor ZoneEventProgressBackColor = FLinearColor(0.0f, 0.0f, 0.0f, 0.6f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FLinearColor JamOverlayColor = FLinearColor(0.02f, 0.025f, 0.03f, 0.45f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FLinearColor JamNoiseColor = FLinearColor(0.8f, 0.8f, 0.8f, 0.35f);

	/** 100x100 픽셀당 그리는 잡음 개수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0"))
	float JamNoiseDensity = 16.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.01", Units = "s"))
	float JamNoiseFrameSeconds = 0.08f;

	/** 위에서 아래로 흐르는 띠 개수. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0"))
	int32 JamBandCount = 2;

	/** 흐르는 띠 색. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FLinearColor JamBandColor = FLinearColor(0.85f, 0.9f, 0.95f, 0.12f);

	/** 잡음 영역 높이에 대한 띠 높이 비율. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JamBandHeightRatio = 0.08f;

	/** 띠가 한 바퀴 도는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.01", Units = "s"))
	float JamBandPeriodSeconds = 2.4f;

	/** 신호가 한 번 끊기는 평균 주기. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.01", Units = "s"))
	float JamDropoutIntervalSeconds = 5.0f;

	/** 신호가 한 번 끊겨 있는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0", Units = "s"))
	float JamDropoutSeconds = 0.35f;

	/** 신호가 끊겼을 때 지도에 덮는 색. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FLinearColor JamDropoutColor = FLinearColor(0.01f, 0.012f, 0.015f, 0.92f);

	/** 신호가 끊겼을 때 표시하는 문구. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FText JamDropoutLabelText;

	/** 경고 중 잡음이 한 번 보이는 시간. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0", Units = "s"))
	float JamWarningBurstSeconds = 0.18f;

	/** 경고 중 잡음이 반복되는 주기. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.01", Units = "s"))
	float JamWarningBurstInterval = 1.1f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FText JamLabelText;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming")
	FLinearColor JamLabelColor = FLinearColor::White;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0"))
	float JamLabelTopPadding = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0", Units = "Hz"))
	float JammedAllyBlinkHz = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map|Jamming", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JammedAllyMinAlpha = 0.15f;

protected:
	/** HUD에서 미니맵 전체를 감싸는 위젯. */
	UPROPERTY(EditDefaultsOnly, Category = "Map|Style", meta = (EditCondition = "Mode == EASMapWidgetMode::Minimap"))
	TSubclassOf<UASMinimapFrameWidget> MinimapFrameClass;

	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(
		const FPaintArgs& Args,
		const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements,
		int32 LayerId,
		const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

private:
	struct FMapView
	{
		FVector2D UVMin = FVector2D::ZeroVector;
		FVector2D UVMax = FVector2D::UnitVector;
		FVector2D Position = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;

		FVector2D Pivot = FVector2D::ZeroVector;
		double RotationCos = 1.0;
		double RotationSin = 0.0;

		FVector2D Rotate(const FVector2D& Point, bool bInverse = false) const
		{
			const double Sin = bInverse ? -RotationSin : RotationSin;
			return FVector2D(Point.X * RotationCos - Point.Y * Sin, Point.X * Sin + Point.Y * RotationCos);
		}

		bool IsRotated() const { return RotationSin != 0.0 || RotationCos != 1.0; }

		FVector2D GetUVRange(bool bRotated) const
		{
			const FVector2D Range = UVMax - UVMin;
			return bRotated && Range.X > 0.0 && Range.Y > 0.0
				? Range : Range.ComponentMax(FVector2D(UE_KINDA_SMALL_NUMBER));
		}

		FVector2D UVToLocal(const FVector2D& UV, bool bApplyRotation = true) const
		{
			const bool bRotated = IsRotated();
			const FVector2D Local = Position + (UV - UVMin) / GetUVRange(bRotated) * Size;
			return bApplyRotation && bRotated ? Pivot + Rotate(Local - Pivot) : Local;
		}

		FVector2D LocalToUV(const FVector2D& Local) const
		{
			const bool bRotated = IsRotated();
			const FVector2D Unrotated = bRotated ? Pivot + Rotate(Local - Pivot, true) : Local;
			return UVMin + (Unrotated - Position) / Size * GetUVRange(bRotated);
		}

		FVector2D ClampToBounds(const FVector2D& Local) const
		{
			return Local.ComponentMax(Position).ComponentMin(Position + Size);
		}
	};

	/** 마지막으로 그린 뷰를 저장해 핑 입력과 카메라 이동에 같은 좌표 변환을 쓴다. */
	mutable FMapView PaintedView;
	mutable TWeakObjectPtr<const UASMapDefinition> PaintedDefinition;
	mutable FVector2D PaintedLocalSize = FVector2D::ZeroVector;
	mutable EASMapWidgetMode PaintedMode = EASMapWidgetMode::Minimap;
	mutable int32 DrawnPingCount = 0;
	mutable int32 DrawnPassageDotCount = 0;
	TWeakObjectPtr<UASMapViewModel> MarkerViewModel;
	void BindMarkerViewModel(UASMapViewModel* ViewModel);
	void InvalidateMarkerPaint();

	mutable bool bPaintedZoneEvents = false;
	mutable bool bPaintedLocalJammed = false;
	mutable bool bPaintedJamWarning = false;
	mutable bool bPaintedJammedAllies = false;
	mutable bool bPaintedNightSpawnRings = false;
	bool bDraggingCamera = false;

	bool MoveCameraToExpandedLocal(FVector2D Local);

	/** 구역마다 월드 공간 삼각형을 한 번만 계산한다. */
	struct FZoneAreaCache
	{
		TArray<TArray<FVector2D>> WorldTriangles;
		/** 도형 합집합의 바깥 경계 구간. 시작·끝 점을 짝으로 담는다. */
		TArray<FVector2D> WorldBorderSegments;
		/** 이어지는 경계 구간을 묶은 선. 닫힌 선은 시작점을 잇도록 둘째 점을 끝에 한 번 더 담는다. */
		TArray<TArray<FVector2D>> WorldBorderChains;
		/** 통로 원 안에 든 경계선 조각(월드 XY). 그릴 때 화면 간격으로 점을 놓는다. */
		TArray<TArray<FVector2D>> WorldPassageChains;
		int32 DangerLevel = INDEX_NONE;
		int32 PendingDelta = 0;
		bool bUseLabelPlate = false;
		FText DisplayName;
		FText Label;
		FText BadgeText;
		FSlateFontInfo Font;
		FVector2D LabelSize = FVector2D(120.0, 16.0);
		FVector2D BadgeSize = FVector2D::ZeroVector;
	};

	FZoneAreaCache& GetCachedZoneArea(const AASMapZone* Zone) const;
	mutable TMap<TWeakObjectPtr<const AASMapZone>, FZoneAreaCache> ZoneAreaCache;

	struct FLocalZoneTriangle
	{
		FVector2D Points[3];
		FBox2D Bounds{ForceInit};

		bool operator==(const FLocalZoneTriangle& Other) const
		{
			return Points[0] == Other.Points[0] && Points[1] == Other.Points[1] && Points[2] == Other.Points[2];
		}
	};

	struct FJamNoiseStreak
	{
		FVector2D Position;
		FVector2D Size;
		float Opacity;
	};

	struct FJamNoiseCache
	{
		int32 FrameIndex = INDEX_NONE;
		int32 Count = 0;
		FVector2D Origin = FVector2D::ZeroVector;
		FVector2D Size = FVector2D::ZeroVector;
		FMapView View;
		TArray<FLocalZoneTriangle> ZoneTriangles;
		TArray<FJamNoiseStreak> Streaks;
	};

	mutable FJamNoiseCache JamNoiseCache;

	bool ComputeView(const FVector2D& LocalSize, const UASMapDefinition* Definition, double CameraYaw, FMapView& OutView) const;
	float GetZoneFillOpacity(int32 Danger) const;
	FLinearColor GetMarkerColor(uint8 MarkerType, EASMapIconType& OutIconType) const;

	/** 한 번의 그리기에서 레이어 함수들이 공유하는 값. */
	struct FPaintContext;
	int32 DrawExpandedMap(const FPaintContext& Context, const UASMapWorldSubsystem& Subsystem, bool bDrawFog, int32 Layer) const;
	bool DrawIcon(const FPaintContext& Context, EASMapIconType Type, const FVector2D& Center, float DefaultSize,
		const FLinearColor& Color, int32 Layer, bool bForceTint = false) const;
	void DrawMarker(const FPaintContext& Context, EASMapIconType Type, const FVector2D& Center, float Size,
		const FLinearColor& Color, int32 Layer) const;
	void DrawZones(const FPaintContext& Context, const UASMapStateComponent& MapState, const UASMapWorldSubsystem& Subsystem,
		TConstArrayView<FASZoneEventMapEntry> ZoneEvents, int32 FillLayer, int32 PatternLayer, int32 BorderLayer, int32 LabelLayer) const;
	void DrawCameraView(const FPaintContext& Context, const APlayerController& Controller, int32 Layer) const;
	/** 아래에서부터 상호작용 대상, 일반 적, 목표물, 정예 적 순으로 그린다. */
	void DrawVisibilityMarkers(const FPaintContext& Context, const UASVisionWorldSubsystem& VisionSubsystem,
		int32 Layer, bool bLocalJammed) const;
	/** 보스는 팀 시야와 상관없이 다른 적 마커 위에 그린다. */
	void DrawBossMarkers(const FPaintContext& Context, const UASVisionWorldSubsystem& VisionSubsystem, int32 Layer) const;
	void DrawLocationMarkers(const FPaintContext& Context, const TArray<FVector>& Locations, EASMapIconType Type,
		const FLinearColor& Color, int32 Layer) const;
	/** Layer부터 테두리, 채우기, 재등장 링과 글자를 그린다. */
	void DrawCampMarkers(const FPaintContext& Context, int32 Layer) const;
	void DrawQuestMarkers(const FPaintContext& Context, int32 Layer) const;
	void DrawJammingOverlay(const FPaintContext& Context, const UASMapWorldSubsystem& Subsystem, const UWorld& World,
		int32 Layer, double MinimapHeaderHeight, bool bWarningPreview) const;
	void DrawPings(const FPaintContext& Context, int32 Layer) const;
	/** Layer부터 사망 마커, 시야 표시, 아군 마커를 그린다. 로컬 마커는 LocalPlayerBaseLayer 기준으로 그린다. */
	void DrawPlayers(const FPaintContext& Context, const UWorld& World, const UASMapViewModelSubsystem* ViewModelSubsystem,
		int32 Layer, int32 LocalPlayerBaseLayer) const;
	/** 미니맵 머리 띠. Layer부터 세 레이어를 쓰고 띠 아래쪽 Y 좌표를 반환한다. */
	double DrawMinimapHeader(const FPaintContext& Context, const UASMapStateComponent& MapState, int32 Layer) const;
	/** 예고 구역 깜빡임 값(0~1). 밤 마지막 구간이 아니면 0.5로 고정한다. */
	float GetPendingPulse(bool bCanDrawCustomVerts) const;

	/** 기본 브러시: 사각형과 다각형에 전달한 색상으로 틴트한다. */
	FSlateBrush SolidBrush;
	/** 몬스터 기본 마커용 원 브러시 */
	FSlateBrush CircleBrush;
	FSlateBrush MapTextureBrush;
	FSlateBrush FogBrush;

	void RefreshZoneEventBrushes(const UASZoneEffectDefinition* Effects);
	TWeakObjectPtr<const UASZoneEffectDefinition> CachedZoneEffects;
	TSharedPtr<FStreamableHandle> ZoneEventPatternLoad;
	TMap<FName, FSlateBrush> ZoneEventPatternBrushes;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ZoneEventPatternInstances;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UTexture2D>, FSlateBrush> PlayerPortraitBrushes;
	TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> PlayerPortraitLoadHandles;
};
