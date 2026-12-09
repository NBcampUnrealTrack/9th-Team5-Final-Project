#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/Framework/ASGameTypes.h"
#include "MapSystem/Zone/ASMapRuleEngine.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "ASMapGameFlowComponent.generated.h"

class AASGameState;
class UASMapDefinition;
class UASMapStateComponent;

/**
 * 구역 시스템의 흐름과 맵 규칙을 처리하는 서버 전용 통합 지점.
 * GameMode의 기본 서브오브젝트로 추가한 뒤 맵 설정을 구성한다.
 * 등록된 구역 액터와 공유 맵 상태를 초기화·검증하고, 준비되면 맵을 시작한다.
 * AASGameState의 낮/밤 단계에 위험도 규칙을 적용하고 결과 시 맵을 중지한다.
 * 현재 상태는 GameState의 UASMapStateComponent에만 보관한다.
 */
UCLASS(ClassGroup = (AS), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASMapGameFlowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UASMapGameFlowComponent();

	/**
	 * 설정과 공유 상태를 연결하고 구역을 등록·검증한다.
	 * 성공하면 맵을 시작하고 현재 단계를 적용한다. 실패하면 오류를 로그와 GetValidationErrors에 남긴다.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Map")
	bool InitializeMap(UASMapDefinition* InMapDefinition, UASMapStateComponent* InMapState);

	/** 새 매치의 런타임 상태를 초기화하고 처리를 시작한다. 맵이 준비되어 있어야 한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Map")
	bool StartMap(int32 InMatchSeed);

	/** GameState가 결정한 스텝 (날짜, 낮/밤). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Map")
	void HandlePhaseChanged(const FASMapPhaseContext& PhaseContext);

	/** 처리를 중지한다. 최종 구역 상태는 결과 UI용으로 유지한다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Map")
	void StopMap();

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	FName FindZoneAtLocation(const FVector& Location) const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	bool IsMapReady() const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	bool IsMapRunning() const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	int32 GetMatchSeed() const { return ActiveMatchSeed; }

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	TArray<FString> GetValidationErrors() const { return ValidationErrors; }

	/** 초기화 전에는 요청 시 설정 에셋을 읽는다. 시야와 구역 효과도 이 정의를 사용한다. */
	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASMapDefinition* GetMapDefinition() const;

	UFUNCTION(BlueprintPure, Category = "AS|Map")
	UASMapStateComponent* GetMapState() const { return MapState.Get(); }

	/** 현재 상태를 로그에 기록한다. */
	UFUNCTION(BlueprintCallable, Category = "AS|Map|Debug")
	void DumpState() const;

	/** 맵 규칙을 재시작하고 현재 낮/밤 단계를 다시 적용한다. 시드 0은 무작위 시드를 고른다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AS|Map")
	void RestartMap(int32 NewSeed);

#if !UE_BUILD_SHIPPING
	bool DebugSetZoneDanger(FName ZoneId, int32 DangerLevel);
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Map")
	TSoftObjectPtr<UASMapDefinition> MapDefinition;

	/** 0이면 시작 시 무작위 시드를 고른다. 같은 선택을 재현하려면 값을 지정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Map")
	int32 MatchSeed = 0;

private:
	UFUNCTION()
	void HandleGamePhaseChanged(EGamePhase NewPhase);

	void ApplyCurrentPhase();

	/** 수정한 스냅샷을 MapState에 다시 기록한다. 구역 변경 알림은 MapState가 보낸다. */
	void WriteSnapshot(const FASMapStateSnapshot& WorkingState);
	bool ValidateLevel(TArray<FString>& OutErrors) const;
	/** 양의 면적으로 겹치는 구역 쌍을 경고한다. 초기화 검증 오류에는 포함하지 않는다. */
	void LogZoneOverlaps() const;
	void CollectLevelZones() const;
	/** 등록된 액터의 구역 설정을 만든다. */
	void BuildZoneConfigs(TArray<FASZoneConfig>& OutConfigs) const;
	/** 서버에서 생존 플레이어가 있는 구역을 조사한다. */
	TSet<FName> BuildZonesWithPlayers() const;

	UPROPERTY(Transient)
	TWeakObjectPtr<AASGameState> GameState;

	UPROPERTY(Transient)
	TWeakObjectPtr<UASMapStateComponent> MapState;

	UPROPERTY(Transient)
	TObjectPtr<UASMapDefinition> ActiveMapDefinition;

	bool bMapDefinitionInitialized = false;
	FASMapRuleEngine RuleEngine;
	TArray<FString> ValidationErrors;

	/** 설정 시드와 구분하여 현재 매치에서 실제로 사용한 시드를 보관한다. */
	int32 ActiveMatchSeed = 0;
};
