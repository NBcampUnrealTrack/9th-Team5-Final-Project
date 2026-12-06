#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "GameplayTagContainer.h"
#include "MapSystem/Ping/ASPingTypes.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "ASMapStateComponent.generated.h"

class APlayerState;
class UAbilitySystemComponent;
class UASMapDefinition;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASOnMapStateEventSignature);

/**
 * 공유 맵 상태를 보관하는 유일한 곳. GameState의 기본 서브오브젝트.
 *
 * 서버는 전체 스냅샷을 기록한다. 클라이언트는 이를 단일 복제
 * 프로퍼티로 받고, 컴포넌트가 차이를 이벤트로 변환한다. 서버는
 * 같은 이벤트를 명시적으로 발생시켜 리슨 서버 호스트의 UI도 갱신한다.
 *
 * UI는 먼저 GetSnapshot()을 읽고 (늦은 참가, 위젯 재개방) 이후
 * OnMapStateUpdated를 구독해야 한다. 이벤트만으로는 상태의 기준이 될 수 없다.
 */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASMapStateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASMapStateComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	const FASMapStateSnapshot& GetSnapshot() const { return Snapshot; }

	UFUNCTION(BlueprintPure, Category = "AS|Map", meta = (DisplayName = "Get Map Snapshot"))
	FASMapStateSnapshot GetSnapshotCopy() const { return Snapshot; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	bool GetZoneState(FName ZoneId, FASZoneRuntimeState& OutState) const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	bool IsMapReady() const { return Snapshot.bMapReady; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASMapDefinition* GetMapDefinition() const { return MapDefinition; }

	/** 모든 캠프의 위치와 재등장 예상 시각. UI가 주기적으로 읽으므로 이벤트는 없다. */
	const TArray<FASCampMarkerState>& GetCampMarkers() const { return CampMarkers; }

	int32 GetNightCampSpawnedCount() const { return NightCampSpawnedCount; }

	/** 월드에 남아 있는 모든 상자의 위치. UI가 주기적으로 읽는다. */
	const TArray<FASLootChestMarkerState>& GetLootChestMarkers() const { return LootChestMarkers; }

	/** 구역에서 경고 또는 진행 중인 이벤트를 일정 순서로 반환한다. */
	void GetZoneEventStates(FName ZoneId, double ServerTime, TArray<FASZoneEventStatus>& Out) const;

	/** 모든 플레이어에게 공유하는 핑 목록. UI는 핑 서브시스템에서 만료를 걸러 읽는다. */
	const TArray<FASPingState>& GetPings() const { return Pings; }

	/** 죽은 플레이어의 사망 위치. 리스폰해 사망 태그가 빠지면 없어진다. */
	bool GetDeathLocation(const APlayerState* PlayerState, FVector& OutLocation) const;

	// 서버 측 기록.

	void ServerSetMapDefinition(UASMapDefinition* InMapDefinition);

	/** 스냅샷을 교체하고 차이를 로컬에 브로드캐스트한다. 서버 전용. */
	void ServerWriteSnapshot(const FASMapStateSnapshot& NewSnapshot);

	/** 캠프 상태를 교체한다. 서버 전용(구역 스폰이 기록). */
	void ServerWriteCampMarkers(const TArray<FASCampMarkerState>& NewCampMarkers);

	void ServerWriteNightCampSpawnedCount(int32 NewCount);

	/** 상자 상태를 교체한다. 서버 전용(구역 상자 스폰이 기록). */
	void ServerWriteLootChestMarkers(const TArray<FASLootChestMarkerState>& NewLootChestMarkers);

	/** 구역 이벤트 일정을 교체한다. 서버 전용(구역 효과 컴포넌트가 기록). */
	void ServerWriteZoneEvents(const TArray<FASZoneEventState>& NewZoneEvents);

	/** 핑 목록을 교체한다. 서버 전용. */
	void ServerWritePings(const TArray<FASPingState>& NewPings);

	/** 스냅샷이 변경되면 발생한다. */
	UPROPERTY(BlueprintAssignable, Category = "AS|Map")
	FASOnMapStateEventSignature OnMapStateUpdated;

	/** MatchId 변경: 새 매치의 시작을 알린다. */
	UPROPERTY(BlueprintAssignable, Category = "AS|Map")
	FASOnMapStateEventSignature OnMatchReset;

private:
	friend class UASPingSubsystem;

	UFUNCTION()
	void OnRep_Snapshot(const FASMapStateSnapshot& OldSnapshot);

	UFUNCTION()
	void OnRep_MapDefinition();

	/** 목록 복제 사이에 밀려난 핑도 모든 참가자에게 알려 준다. */
	UFUNCTION(NetMulticast, Reliable)
	void MulticastPingAdded(const FASPingState& Ping);

	void BroadcastDifference(const FASMapStateSnapshot& OldSnapshot, const FASMapStateSnapshot& NewSnapshot);

	/** 서버: 새 플레이어의 사망 태그를 구독하고, 떠난 플레이어의 구독과 마커를 정리한다. */
	void RefreshDeathWatches();
	void HandleDeadTagChanged(FGameplayTag Tag, int32 NewCount, TWeakObjectPtr<APlayerState> WeakPlayerState);
	void SetDeathMarker(APlayerState* PlayerState, bool bDead);

	struct FDeathWatch
	{
		TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
		FDelegateHandle Handle;
	};
	TMap<TWeakObjectPtr<APlayerState>, FDeathWatch> DeathWatches;
	FTimerHandle DeathWatchTimer;

	UPROPERTY(ReplicatedUsing = OnRep_Snapshot)
	FASMapStateSnapshot Snapshot;

	UPROPERTY(ReplicatedUsing = OnRep_MapDefinition)
	TObjectPtr<UASMapDefinition> MapDefinition;

	UPROPERTY(Replicated)
	TArray<FASCampMarkerState> CampMarkers;

	UPROPERTY(Replicated)
	int32 NightCampSpawnedCount = 0;

	UPROPERTY(Replicated)
	TArray<FASLootChestMarkerState> LootChestMarkers;

	UPROPERTY(Replicated)
	TArray<FASZoneEventState> ZoneEvents;

	UPROPERTY(Replicated)
	TArray<FASPingState> Pings;

	UPROPERTY(Replicated)
	TArray<FASDeathMarkerState> DeathMarkers;
};
