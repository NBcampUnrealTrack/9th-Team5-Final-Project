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
 * 밤 시작에 시드 셔플과 생존 플레이어 존재에 따른 확률로 다음 낮의 위험도 상승 구역을 추첨한다.
 * 2일차부터 낮 시작에 당첨 구역의 위험도를 1씩 올린다. 직전 밤을 건너뛰면 낮 시작에 추첨한다.
 * 현재 상태는 호출자가 전달하는 공유 스냅샷에만 저장한다.
 * 엔진은 정적 설정, 매치 시드와 처리한 스텝 키만 유지한다.
 */
class APOCALYPSESURVIVAL_API FASMapRuleEngine
{
public:
	void Configure(const TArray<FASZoneConfig>& InZones);

	/** 구역을 초기 위험도로 되돌리고 스텝 중복 기록을 지운다. MatchId는 유지한다. */
	void ResetMatch(int32 InMatchSeed, FASMapStateSnapshot& State);

	/**
	 * 낮/밤 스텝을 기록하고, 밤 시작에 다음 낮의 상승 구역을 추첨한다.
	 * 2일차부터 낮 시작에 상승을 적용한다. 직전 밤을 건너뛰면 낮 시작에 추첨해 적용한다.
	 * ZonesWithPlayers는 추첨 시점에 생존 플레이어가 있는 구역이다. 중복 키는 상태를 그대로 두고 false를 반환한다.
	 */
	bool BeginStep(FASMapStateSnapshot& State, const FASMapPhaseContext& Context,
		const FASZoneDangerScheduleRow& Rule, const TSet<FName>& ZonesWithPlayers);

private:
	void DrawDangerRises(FASMapStateSnapshot& State, FName PhaseKey, const FASZoneDangerScheduleRow& Rule,
		const TSet<FName>& ZonesWithPlayers, TFunctionRef<void(FASZoneRuntimeState&)> OnSelected) const;

	TArray<FASZoneConfig> Zones;
	TSet<FName> ProcessedPhaseKeys;
	int32 MatchSeed = 0;
};
