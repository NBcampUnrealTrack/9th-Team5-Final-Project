#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "GameFramework/Actor.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "MapSystem/Spawn/ASSpawnPointTypes.h"
#include "ASMapZone.generated.h"

class UASMapPolygonAreaComponent;
class USceneComponent;
class UPrimitiveComponent;
class UASZoneSpawnPointDebugComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UDataTable;

/**
 * 고정 맵 구역 중 하나. 레벨에 배치하며 모든 머신에 존재한다.
 *
 * 구역 영역은 다각형 영역과 박스, 구, 캡슐 등 도형 컴포넌트의 합집합이다.
 * 다각형은 스플라인 점을 드래그해 편집하고 Alt+드래그로 점을 추가하며
 * 컨텍스트 메뉴에서 점을 삭제한다. 접선은 무시한다. 컴포넌트에 "NotArea"
 * 태그를 붙이면 제외한다. 영역에는 충돌이 없다. 포함 여부를 직접 계산하므로
 * 순간이동, 리스폰, 중첩 볼륨에서도 중복 집계되지 않는다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASMapZone : public AActor
{
	GENERATED_BODY()

public:
	AASMapZone();

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FName GetZoneId() const { return ZoneId; }

	/** 이름이 비어 있으면 구역 ID를 표시한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FText GetDisplayName() const { return DisplayName.IsEmpty() ? FText::FromName(ZoneId) : DisplayName; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	int32 GetInitialDangerLevel() const { return InitialDangerLevel; }

	/** 이 구역의 HUD와 지도 표시 이름. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Map")
	FText DisplayName;

	/** 매치 시작 시 위험도 (1..5). */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Map", meta = (ClampMin = "1", ClampMax = "5"))
	int32 InitialDangerLevel = ASMap::MinDangerLevel;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary")
	bool bShowBoundary = true;

	/** 구역 경계선 색. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary")
	FLinearColor BoundaryColor = FLinearColor::White;

	/** 탐지한 바닥에서 경계선까지의 높이. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary", meta = (Units = "cm"))
	float BoundaryHeight = 20.f;

	/** 경계선을 따라 바닥 높이를 샘플링하는 간격. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary", meta = (Units = "cm", ClampMin = "25"))
	float BoundarySampleSpacing = 100.f;

	/** 수면이 충돌 없는 판일 때 켠다. 땅이 수면보다 낮으면 경계선을 수면에서 BoundaryHeight만큼 올린다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary", meta = (InlineEditConditionToggle))
	bool bBoundaryAboveWater = false;

	/** 수면의 월드 Z. 경계선의 최소 높이는 이 값에 BoundaryHeight를 더한 값이다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary", meta = (EditCondition = "bBoundaryAboveWater", Units = "cm"))
	float BoundaryWaterSurfaceZ = 0.f;

	/** 겹치는 리본과 원판에도 같은 밀도를 유지하는 디더 마스크 불투명도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Boundary", meta = (ClampMin = "0", ClampMax = "1"))
	float BoundaryOpacity = 0.7f;

	UPROPERTY(EditDefaultsOnly, Category = "Boundary")
	TObjectPtr<UMaterialInterface> BoundaryMaterial;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	bool ContainsLocation(const FVector& Location) const;

	/** 영역 컴포넌트의 월드 XY 외곽선 (맵 위젯에서 사용). */
	const TArray<TArray<FVector2D>>& GetAreaOutlines() const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FVector GetZoneCenter() const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	TArray<FTransform> GetSpawnTransforms() const;

	/** 모든 지점의 월드 변환과 구역 범위의 캠프 번호를 반환한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map")
	TArray<FASZoneSpawnPointEntry> GetSpawnPointEntries() const;

	/** 오류가 있으면 이 구역의 캠프만 비활성화한다. 누락된 테이블도 여기에 포함한다. */
	bool ValidateCampTable(TArray<FString>& OutWarnings) const;

	const UDataTable* GetCampTable() const { return CampTable; }

	/** 상자 후보 테이블을 반환한다. */
	const UDataTable* GetChestTable() const { return ChestTable; }

	/** 상자 지점의 월드 변환과 그룹 번호를 반환한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map")
	TArray<FASZoneChestPointEntry> GetChestSpawnPointEntries() const;

	/** 오류가 있으면 이 구역의 상자만 비활성화한다. 배치 경고는 허용한다. */
	bool ValidateChestTable(TArray<FString>& OutWarnings) const;

	const FASZoneSpawnSettings& GetSpawnSettings() const { return SpawnSettings; }

	/** 공통 지점의 영역과 캠프 번호를 검증해 OutWarnings에 경고를 추가한다. */
	void ValidateSpawnPoints(TArray<FString>& OutWarnings) const;

	/** 상자 지점의 영역과 그룹 번호를 검증해 경고를 추가한다. */
	void ValidateChestSpawnPoints(TArray<FString>& OutWarnings) const;

	bool HasAreaShapes() const;

	/** 모든 다각형 오류에 구역 ID와 컴포넌트 이름을 붙여 추가한다. */
	bool ValidateArea(TArray<FString>& OutErrors) const;

	/** 이 구역 하나만으로 판단할 수 있는 검사. 맵 초기화를 막는 문제는 OutErrors, 나머지는 OutWarnings에 추가한다. */
	void ValidateZone(TArray<FString>& OutErrors, TArray<FString>& OutWarnings) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

#if WITH_EDITOR
	virtual void PostEditMove(bool bFinished) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditUndo() override;
#endif

private:
	void RefreshAreaShapes() const;
	void BuildBoundary();
	void FillBoundaryInstances();
	void RebuildBoundaryInstances();

	/** 활성 타일이 있는 상태에서 빌드가 끝나거나 활성 타일 수가 몇 번 연속 같으면 경계선을 한 번 다시 그린다. */
	void PollBoundaryNavigation();

#if WITH_EDITOR
	void RefreshDebugComponents();
#endif

	/** 레벨 안에서 고유한 구역 식별자. None은 초기화 오류다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone", meta = (AllowPrivateAccess = "true"))
	FName ZoneId;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Spawn", meta = (AllowPrivateAccess = "true", RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneCampRow"))
	TObjectPtr<UDataTable> CampTable;

	/** 공통 상대 지점 목록. 캠프도 밤 웨이브 후보로 사용한다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Spawn", meta = (AllowPrivateAccess = "true"))
	TArray<FASZoneSpawnPointEntry> ZoneSpawnPoints;

	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Spawn|Chest", meta = (AllowPrivateAccess = "true", RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASZoneChestRow"))
	TObjectPtr<UDataTable> ChestTable;

	/** 상자 스폰 지점. 몬스터 지점과 분리해 밤 웨이브 후보로 쓰지 않는다. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Spawn|Chest", meta = (AllowPrivateAccess = "true"))
	TArray<FASZoneChestPointEntry> ChestSpawnPoints;

	UPROPERTY(EditInstanceOnly, Category = "Spawn")
	FASZoneSpawnSettings SpawnSettings;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	/** 기본 다각형 영역. 뷰포트에서 점을 편집하거나 영역 컴포넌트를 추가한다. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UASMapPolygonAreaComponent> MainPolygon;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BoundaryPlaneMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> BoundaryCylinderMesh;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> BoundaryComponent;

	/** 안쪽 중심선 꼭짓점의 둥근 이음새. */
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> BoundaryJointComponent;

	FTimerHandle BoundaryNavPollTimerHandle;
	int32 BoundaryNavPollCount = 0;
	int32 BoundaryNavTileCount = 0;
	int32 BoundaryNavStablePolls = 0;

#if WITH_EDITORONLY_DATA
	/** 레벨 편집 중 선택 여부와 무관하게 일반·캠프 스폰 지점을 표시한다. */
	UPROPERTY()
	TObjectPtr<UASZoneSpawnPointDebugComponent> SpawnPointDebugComponent;
#endif

	/** 영역 컴포넌트는 이 액터가 소유한다. 약한 포인터로 리플렉션 대상인 가변 캐시를 피한다. */
	mutable TArray<TWeakObjectPtr<UPrimitiveComponent>> CachedAreaShapes;
	// 플레이 중 영역 도형이 바뀌어도 외곽선·중심 캐시는 갱신되지 않는다 (포함 판정은 컴포넌트를 직접 검사하므로 영향 없음).
	mutable TArray<TArray<FVector2D>> CachedOutlines;
	mutable FVector CachedCenter = FVector::ZeroVector;

	mutable bool bAreaShapesCached = false;
};
