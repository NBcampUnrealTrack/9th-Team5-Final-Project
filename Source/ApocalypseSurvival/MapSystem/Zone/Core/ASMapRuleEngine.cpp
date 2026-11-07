#include "MapSystem/Zone/Core/ASMapRuleEngine.h"

#include "Math/RandomStream.h"
#include "Misc/Crc.h"

void FASMapRuleEngine::Configure(const TArray<FASZoneConfig>& InZones)
{
	Zones = InZones;
	Zones.Sort([](const FASZoneConfig& A, const FASZoneConfig& B)
	{
		return A.ZoneId.LexicalLess(B.ZoneId);
	});
	ZoneIndex.Reset();
	for (int32 Index = 0; Index < Zones.Num(); ++Index)
	{
		ZoneIndex.Add(Zones[Index].ZoneId, Index);
	}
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
	const FASZoneDangerScheduleRow& Rule, const TMap<FName, FASZonePlayerPresence>& PlayerPresence,
	FASMapEngineEvents& OutEvents)
{
	const FName PhaseKey = Context.GetPhaseKey();
	if (ProcessedPhaseKeys.Contains(PhaseKey))
	{
		return false;
	}
	ProcessedPhaseKeys.Add(PhaseKey);
	State.CurrentPhase = Context;
	const int32 Quota = Rule.MaxRaisedZonesDay;
	if (Context.DayPhase != EASDayPhase::Day || Context.Day <= 1 || Quota <= 0)
	{
		return true;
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
		const float Chance = PlayerPresence.FindRef(Zone->ZoneId).bHasPlayers ? Rule.PlayerZoneChance : Rule.BaseChance;
		if (Stream.FRand() < Chance)
		{
			++Zone->DangerLevel;
			++RaisedZoneCount;
			OutEvents.ChangedZones.Add(Zone->ZoneId);
			if (RaisedZoneCount == Quota)
			{
				break;
			}
		}
	}
	return true;
}
