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

bool FASMapRuleEngine::WillDrawDanger(const FASMapPhaseContext& Context) const
{
	if (ProcessedPhaseKeys.Contains(Context.GetPhaseKey()))
	{
		return false;
	}
	if (Context.DayPhase == EASDayPhase::Night)
	{
		return Context.Day >= 1;
	}
	if (Context.DayPhase != EASDayPhase::Day || Context.Day < 2)
	{
		return false;
	}

	FASMapPhaseContext PreviousNight;
	PreviousNight.Day = Context.Day - 1;
	PreviousNight.DayPhase = EASDayPhase::Night;
	return !ProcessedPhaseKeys.Contains(PreviousNight.GetPhaseKey());
}

bool FASMapRuleEngine::BeginStep(FASMapStateSnapshot& State, const FASMapPhaseContext& Context,
	const FASZoneDangerScheduleRow& Rule, const TSet<FName>& ZonesWithPlayers, const TMap<FName, float>& ZoneClearRatios,
	float RisePlayerMultiplier, float StayPlayerMultiplier)
{
	const FName PhaseKey = Context.GetPhaseKey();
	if (ProcessedPhaseKeys.Contains(PhaseKey))
	{
		return false;
	}

	const bool bDraw = WillDrawDanger(Context);
	ProcessedPhaseKeys.Add(PhaseKey);
	State.CurrentPhase = Context;

	if (bDraw)
	{
		DrawDangerChanges(State, PhaseKey, Rule, ZonesWithPlayers, ZoneClearRatios,
			RisePlayerMultiplier, StayPlayerMultiplier, Context.DayPhase == EASDayPhase::Night);
	}
	else if (Context.DayPhase == EASDayPhase::Day && Context.Day >= 2)
	{
		for (FASZoneRuntimeState& Zone : State.Zones)
		{
			const int32 Delta = Zone.GetPendingDangerDelta();
			if (Delta != 0)
			{
				Zone.DangerLevel = FMath::Clamp(Zone.DangerLevel + Delta, ASMap::MinDangerLevel, ASMap::MaxDangerLevel);
			}
			Zone.bDangerRisePending = false;
			Zone.bDangerDropPending = false;
		}
	}
	return true;
}

void FASMapRuleEngine::DrawDangerChanges(FASMapStateSnapshot& State, FName PhaseKey, const FASZoneDangerScheduleRow& Rule,
	const TSet<FName>& ZonesWithPlayers, const TMap<FName, float>& ZoneClearRatios,
	float RisePlayerMultiplier, float StayPlayerMultiplier, bool bPreRoll) const
{
	// FName 내부 인덱스 대신 문자열 CRC를 사용해 같은 매치와 스텝을 재현한다.
	const FString StepString = PhaseKey.ToString().ToLower();
	const uint32 StepHash = FCrc::StrCrc32(*StepString);
	const uint32 Seed = FCrc::MemCrc32(&MatchSeed, sizeof(MatchSeed), StepHash);
	FRandomStream Stream(static_cast<int32>(Seed));
	const double StayWeight = static_cast<double>(Rule.StayWeight) * StayPlayerMultiplier;

	for (FASZoneRuntimeState& Zone : State.Zones)
	{
		const double ClearRatio = ZoneClearRatios.FindRef(Zone.ZoneId);
		const double PlayerZoneRiseMultiplier = ZonesWithPlayers.Contains(Zone.ZoneId) ? Rule.PlayerZoneRiseMultiplier : 1.0;
		const double RiseWeight = Zone.DangerLevel < ASMap::MaxDangerLevel
			? Rule.RiseWeight * PlayerZoneRiseMultiplier * (1.0 - ClearRatio) * RisePlayerMultiplier : 0.0;
		const double DropWeight = Zone.DangerLevel > ASMap::MinDangerLevel ? Rule.MaxDropWeight * ClearRatio : 0.0;
		const double RiseAndStayWeight = RiseWeight + StayWeight;
		const double TotalWeight = RiseAndStayWeight + DropWeight;
		const double Roll = Stream.FRand() * TotalWeight;

		int32 Delta = 0;
		if (TotalWeight > 0.0)
		{
			if (Roll < RiseWeight)
			{
				Delta = 1;
			}
			else if (Roll >= RiseAndStayWeight)
			{
				Delta = -1;
			}
		}

		Zone.bDangerRisePending = bPreRoll && Delta > 0;
		Zone.bDangerDropPending = bPreRoll && Delta < 0;
		if (!bPreRoll)
		{
			Zone.DangerLevel += Delta;
		}
	}
}
