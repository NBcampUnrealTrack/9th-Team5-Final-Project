#pragma once

#include "CoreMinimal.h"
#include "MapSystem/Zone/ASMapTypes.h"
#include "MapSystem/Zone/ASZoneDangerSchedule.h"

/** 등록된 구역 액터의 초기 위험도. */
struct APOCALYPSESURVIVAL_API FASZoneConfig
{
	FName ZoneId;
	int32 InitialDangerLevel = ASMap::MinDangerLevel;
};

/**
 * 밤 시작에 생존 플레이어와 캠프 정리 비율에 따른 가중치로 구역별 위험도 상승·유지·하강을 추첨한다.
 * 2일차부터 낮 시작에 위험도 변화를 적용한다. 직전 밤을 건너뛰면 낮 시작에 추첨한다.
 * 현재 상태는 호출자가 전달하는 공유 스냅샷에만 저장한다.
 * 엔진은 정적 설정, 매치 시드와 처리한 스텝 키만 유지한다.
 */
class APOCALYPSESURVIVAL_API FASMapRuleEngine
{
public:
	void Configure(const TArray<FASZoneConfig>& InZones);

	/** 구역을 초기 위험도로 되돌리고 스텝 중복 기록을 지운다. MatchId는 유지한다. */
	void ResetMatch(int32 InMatchSeed, FASMapStateSnapshot& State);

	/** 이번 스텝에서 새로 위험도를 추첨하는지 확인한다. */
	bool WillDrawDanger(const FASMapPhaseContext& Context) const;

	/**
	 * 낮/밤 스텝을 기록하고, 밤 시작에 가중치로 구역별 위험도 상승·유지·하강을 추첨한다.
	 * 2일차부터 낮 시작에 결과를 적용한다. 직전 밤을 건너뛰면 낮 시작에 추첨해 적용한다.
	 * 접속 인원별 가중치 배율, 생존 플레이어가 있는 구역, 직전 추첨 이후 구역별 캠프 정리 비율을 사용한다.
	 * 중복 키는 상태를 그대로 두고 false를 반환한다.
	 */
	bool BeginStep(FASMapStateSnapshot& State, const FASMapPhaseContext& Context,
		const FASZoneDangerScheduleRow& Rule, const TSet<FName>& ZonesWithPlayers, const TMap<FName, float>& ZoneClearRatios,
		float RisePlayerMultiplier, float StayPlayerMultiplier);

private:
	void DrawDangerChanges(FASMapStateSnapshot& State, FName PhaseKey, const FASZoneDangerScheduleRow& Rule,
		const TSet<FName>& ZonesWithPlayers, const TMap<FName, float>& ZoneClearRatios,
		float RisePlayerMultiplier, float StayPlayerMultiplier, bool bPreRoll) const;

	TArray<FASZoneConfig> Zones;
	TSet<FName> ProcessedPhaseKeys;
	int32 MatchSeed = 0;
};
