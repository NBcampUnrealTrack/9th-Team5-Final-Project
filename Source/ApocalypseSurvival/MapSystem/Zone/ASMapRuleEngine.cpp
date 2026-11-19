#include "MapSystem/Zone/ASMapRuleEngine.h"

#include "Math/RandomStream.h"
#include "Misc/Crc.h"

void FASMapRuleEngine::Configure(const TArray<FASZoneConfig>& InZones)
{
	Zones = InZones;
	Zones.Sort([](const FASZoneConfig& A, const FASZoneConfig& B)
	{
		return A.ZoneId.LexicalLess(B.ZoneId);
	});
}

void FASMapRuleEngine::ResetMatch(int32 InMatchSeed, FASMapStateSnapshot& State)
{
	MatchSeed = InMatchSeed;
	ProcessedPhaseKeys.Reset();
	State.CurrentPhase = FASMapPhaseContext();
	State.Zones.Reset();
	for (const FASZoneConfig& Zone : Zones)
	{
		FASZoneRuntimeState& ZoneState = State.Zones.AddDefaulted_GetRef();
		ZoneState.ZoneId = Zone.ZoneId;
		ZoneState.DangerLevel = FMath::Clamp(Zone.InitialDangerLevel, ASMap::MinDangerLevel, ASMap::MaxDangerLevel);
	}
}

bool FASMapRuleEngine::BeginStep(FASMapStateSnapshot& State, const FASMapPhaseContext& Context,
	const FASZoneDangerScheduleRow& Rule, const TSet<FName>& ZonesWithPlayers)
{
	const FName PhaseKey = Context.GetPhaseKey();
	if (ProcessedPhaseKeys.Contains(PhaseKey))
	{
		return false;
	}
	ProcessedPhaseKeys.Add(PhaseKey);
	State.CurrentPhase = Context;

	const bool bPreRoll = Context.DayPhase == EASDayPhase::Night && Context.Day >= 1;
	const bool bDayRise = Context.DayPhase == EASDayPhase::Day && Context.Day >= 2;
	if (!bPreRoll && !bDayRise)
	{
		return true;
	}

	bool bApplyPending = false;
	if (bDayRise)
	{
		FASMapPhaseContext PreviousNight;
		PreviousNight.Day = Context.Day - 1;
		PreviousNight.DayPhase = EASDayPhase::Night;
		bApplyPending = ProcessedPhaseKeys.Contains(PreviousNight.GetPhaseKey());
	}
	for (FASZoneRuntimeState& Zone : State.Zones)
	{
		if (bApplyPending && Zone.bDangerRisePending)
		{
			Zone.DangerLevel = FMath::Min(Zone.DangerLevel + 1, ASMap::MaxDangerLevel);
		}
		Zone.bDangerRisePending = false;
	}

	if (!bApplyPending)
	{
		DrawDangerRises(State, PhaseKey, Rule, ZonesWithPlayers, [bPreRoll](FASZoneRuntimeState& Zone)
		{
			if (bPreRoll)
			{
				Zone.bDangerRisePending = true;
			}
			else
			{
				++Zone.DangerLevel;
			}
		});
	}
	return true;
}

void FASMapRuleEngine::DrawDangerRises(FASMapStateSnapshot& State, FName PhaseKey, const FASZoneDangerScheduleRow& Rule,
	const TSet<FName>& ZonesWithPlayers, TFunctionRef<void(FASZoneRuntimeState&)> OnSelected) const
{
	const int32 Quota = Rule.MaxRaisedZonesDay;
	if (Quota <= 0)
	{
		return;
	}

	TArray<FASZoneRuntimeState*> EligibleZones;
	for (const FASZoneConfig& Config : Zones)
	{
		FASZoneRuntimeState* ZoneState = State.Zones.FindByPredicate([&Config](const FASZoneRuntimeState& Zone)
		{
			return Zone.ZoneId == Config.ZoneId;
		});
		if (!ZoneState || ZoneState->DangerLevel >= ASMap::MaxDangerLevel)
		{
			continue;
		}
		EligibleZones.Add(ZoneState);
	}

	int32 RaisedZoneCount = 0;
	// FName 내부 인덱스 대신 문자열 CRC를 사용해 같은 매치와 스텝을 재현한다.
	const FString StepString = PhaseKey.ToString().ToLower();
	const uint32 StepHash = FCrc::StrCrc32(*StepString);
	const uint32 Seed = FCrc::MemCrc32(&MatchSeed, sizeof(MatchSeed), StepHash);
	FRandomStream Stream(static_cast<int32>(Seed));

	// ZoneId 순에서 시작해 같은 스트림으로 Fisher-Yates 셔플 후 확률을 추첨한다.
	for (int32 Index = EligibleZones.Num() - 1; Index > 0; --Index)
	{
		EligibleZones.Swap(Index, Stream.RandRange(0, Index));
	}
	for (FASZoneRuntimeState* Zone : EligibleZones)
	{
		const float Chance = ZonesWithPlayers.Contains(Zone->ZoneId) ? Rule.PlayerZoneChance : Rule.BaseChance;
		if (Stream.FRand() < Chance)
		{
			OnSelected(*Zone);
			++RaisedZoneCount;
			if (RaisedZoneCount == Quota)
			{
				break;
			}
		}
	}
}
