#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMapViewModelSubsystem.generated.h"

class AASFogOfWarManager;
class APawn;
class UASMapViewModel;
class UASMapStateComponent;
class UASRadiationGaugeViewModel;
class UASZoneHudViewModel;
class UInputAction;

/**
 * 이 월드의 로컬 플레이어용 맵 뷰모델을 소유하고 최신 상태로 유지한다.
 *
 * 월드 플레이가 시작되면 MVVM 전역 뷰모델 컬렉션에
 * 추가된다 ("ZoneHud", "RadiationGauge", "Map"). 위젯은 Creation Type = Global Viewmodel
 * Collection으로 선택한다. 컬렉션은 게임 인스턴스마다 하나이므로
 * 게임 인스턴스당 로컬 플레이어 한 명을 전제로 한다 (분할 화면 없음).
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMapViewModelSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 이 월드의 로컬 팀 시야로 필터링한 공유 마커 위치. */
	struct FCampMarker
	{
		FVector Location = FVector::ZeroVector;
		/** 전멸한 캠프가 다시 나올 때까지 남은 초. 살아 있는 캠프는 음수다. */
		float RespawnRemainingSeconds = -1.0f;
		/** 전멸 후 처음 본 남은 시간. 진행률 계산용이며 살아 있으면 음수다. */
		float RespawnTotalSeconds = -1.0f;
		bool bAwakened = false;
	};

	struct FMarkerData
	{
		TArray<FVector> MassEnemyMarkerLocations;
		/** 로컬 팀 시야에 한 번이라도 들어온, 아직 남아 있는 상자. */
		TArray<FVector> LootChestMarkerLocations;
		/** Personal active objective regions, visible through fog for navigation. */
		TArray<FVector> QuestMarkerLocations;
		/** 발견했거나 디버그 공개로 표시되는 캠프. */
		TArray<FCampMarker> CampMarkers;
	};

	/** 요청할 때만 수집하며, 0.1초 동안 모든 맵 위젯이 같은 결과를 읽는다. */
	const FMarkerData& GetMarkerData();

	struct FJammedAllyGhost
	{
		FVector Location = FVector::ZeroVector;
		double LastRefreshTime = -1.0;
	};

	const TMap<TWeakObjectPtr<const APawn>, FJammedAllyGhost>& GetJammedAllyGhosts() const { return JammedAllyGhosts; }

	static UASMapViewModelSubsystem* Get(const UObject* WorldContextObject);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASZoneHudViewModel* GetZoneHudViewModel() const { return ZoneHudViewModel; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASRadiationGaugeViewModel* GetRadiationGaugeViewModel() const { return RadiationGaugeViewModel; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASMapViewModel* GetMapViewModel() const { return MapViewModel; }

	UFUNCTION(BlueprintCallable, Category = "AS|Map|Debug")
	void SetShowNightSpawnRing(bool bShow);

	UFUNCTION(BlueprintPure, Category = "AS|Map|Debug")
	bool IsNightSpawnRingShown() const { return bShowNightSpawnRing; }

	UFUNCTION(BlueprintCallable, Category = "AS|Map|Debug")
	void SetShowAllCampMarkers(bool bShow);

	UFUNCTION(BlueprintPure, Category = "AS|Map|Debug")
	bool AreAllCampMarkersShown() const { return bShowAllCampMarkers; }

	UFUNCTION(BlueprintCallable, Category = "AS|Map|Debug")
	void SetShowAllLootChestMarkers(bool bShow);

	UFUNCTION(BlueprintPure, Category = "AS|Map|Debug")
	bool AreAllLootChestMarkersShown() const { return bShowAllLootChestMarkers; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void RefreshZoneHud();
	void RefreshZoneEvents(const APawn* Pawn);
	void RefreshRadiationGauge(const APawn* Pawn);
	void RefreshJammedAllyGhosts(const APawn* LocalPawn);
	FText ResolveToggleMapKeyText();
	void UnregisterViewModels();
	/** 로컬 팀 시야에 들어온 캠프와 상자를 발견 목록에 넣는다(Tick, 0.1초 간격). */
	void DiscoverMarkers();
	void ResetMarkerDiscoveryForMatch(int32 MatchId);
	void RefreshLootChestMarkers(const UASMapStateComponent* State, const AASFogOfWarManager* FogManager);
	/** 깨어난 캠프는 시야 밖에서도 발견한다. */
	void RefreshCampMarkers(const UASMapStateComponent* State, const AASFogOfWarManager* FogManager);

	FMarkerData MarkerData;
	bool bShowNightSpawnRing = false;
	bool bShowAllCampMarkers = false;
	bool bShowAllLootChestMarkers = false;
	double LastMarkerRefreshTime = -1.0;
	TMap<TWeakObjectPtr<const APawn>, FJammedAllyGhost> JammedAllyGhosts;

	/** 이 클라이언트가 발견한 (구역, CampId). 새 매치(MatchId 변경)에서 비운다. */
	TSet<TPair<FName, int32>> DiscoveredCamps;
	struct FCampRespawnTotal
	{
		float ServerTime = -1.0f;
		float TotalSeconds = 0.0f;
	};
	TMap<TPair<FName, int32>, FCampRespawnTotal> CampRespawnTotals;
	TSet<int32> DiscoveredLootChests;
	int32 DiscoveredMatchId = INDEX_NONE;
	double LastDiscoveryTime = -1.0;

	/** 모든 구역을 잠시 벗어났을 때 HUD에 유지할 마지막 구역. */
	FName HeldZoneId;
	double HeldZoneEndTime = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UASZoneHudViewModel> ZoneHudViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UASRadiationGaugeViewModel> RadiationGaugeViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UASMapViewModel> MapViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ToggleMapAction;

	bool bTriedLoadingToggleMapAction = false;
};
