#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMapViewModelSubsystem.generated.h"

class UASMapViewModel;
class UASZoneHudViewModel;

/**
 * 이 월드의 로컬 플레이어용 맵 뷰모델을 소유하고 최신 상태로 유지한다.
 *
 * 월드 플레이가 시작되면 MVVM 전역 뷰모델 컬렉션에
 * 추가된다 ("ZoneHud", "Map"). 위젯은 Creation Type = Global Viewmodel
 * Collection으로 선택한다. 컬렉션은 게임 인스턴스마다 하나이므로
 * 게임 인스턴스당 로컬 플레이어 한 명을 전제로 한다 (분할 화면 없음).
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMapViewModelSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 이 월드의 로컬 팀 시야로 필터링한 공유 마커 위치. */
	struct FMarkerData
	{
		TArray<FVector> MassEnemyMarkerLocations;
		TArray<FVector> LootChestMarkerLocations;
	};

	/** 요청할 때만 수집하며, 0.1초 동안 모든 맵 위젯이 같은 결과를 읽는다. */
	const FMarkerData& GetMarkerData();

	static UASMapViewModelSubsystem* Get(const UObject* WorldContextObject);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual bool IsTickable() const override;
	virtual TStatId GetStatId() const override;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASZoneHudViewModel* GetZoneHudViewModel() const { return ZoneHudViewModel; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASMapViewModel* GetMapViewModel() const { return MapViewModel; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	void RefreshZoneHud();
	void UnregisterViewModels();

	FMarkerData MarkerData;
	double LastMarkerRefreshTime = -1.0;

	/** 모든 구역을 잠시 벗어났을 때 HUD에 유지할 마지막 구역. */
	FName HeldZoneId;
	double HeldZoneEndTime = 0.0;

	UPROPERTY(Transient)
	TObjectPtr<UASZoneHudViewModel> ZoneHudViewModel;

	UPROPERTY(Transient)
	TObjectPtr<UASMapViewModel> MapViewModel;
};
