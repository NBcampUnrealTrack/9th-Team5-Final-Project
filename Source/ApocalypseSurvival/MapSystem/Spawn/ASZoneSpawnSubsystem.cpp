#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Characters/Enemy/AI/ASMonsterAIController.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Shared/ASMapDayRows.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisibilityComponent.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntitySubsystem.h"
#include "MassEntityTemplate.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

namespace
{
	// 산개 위치 탐색의 최대 시도 횟수.
	constexpr int32 ScatterAttemptCount = 24;
	// 예정 회차가 끝난 뒤 남은 물량은 제한 횟수로 재시도한다.
	constexpr int32 MaxWaveRetryTicks = 10;
	// 내비게이션 투영의 수평/수직 탐색 범위.
	constexpr float NavProjectionExtentXY = 100.0f;
	constexpr float NavProjectionExtentZ = 500.0f;

	// 캠프 재시도는 흔하므로 조용히 기록하고, 웨이브 실패는 경고한다.
	void LogSpawnFailure(bool bCamp, const FString& Message)
	{
		if (bCamp)
		{
			UE_LOG(LogApocalypseSurvival, Verbose, TEXT("%s"), *Message);
		}
		else
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("%s"), *Message);
		}
	}

	template <typename T>
	void Shuffle(TArray<T>& Items, FRandomStream& Random)
	{
		for (int32 Index = Items.Num() - 1; Index > 0; --Index)
		{
			Items.Swap(Index, Random.RandRange(0, Index));
		}
	}
}

bool UASZoneSpawnSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASZoneSpawnSubsystem::Deinitialize()
{
	StopAll();
	WavePreloadHandle.Reset();
	Camps.Reset();
	ZoneCampWipes.Reset();
	WavePack.Members.Reset();
	SpawnDefinition = nullptr;
	MapDefinition = nullptr;
	Super::Deinitialize();
}

TStatId UASZoneSpawnSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASZoneSpawnSubsystem, STATGROUP_Tickables);
}

void UASZoneSpawnSubsystem::Activate()
{
	// 활성화는 의도적으로 매치당 한 번(첫 낮)에만 시도한다.
	bActivationAttempted = true;
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!MapState || !MapState->IsMapReady())
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Map is not ready; zone spawn stays inactive and the existing path is used for this match."));
		return;
	}
	UASMapDefinition* Map = UASMapFunctionLibrary::GetMapDefinition(this);
	UASSpawnDefinition* Definition = Map ? Map->SpawnDefinition.Get() : nullptr;
	if (!IsValid(Definition))
	{
		return;
	}

	TArray<FString> Errors;
	if (!Definition->ValidateDefinition(Errors))
	{
		for (const FString& Error : Errors)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] %s"), *Error);
		}
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Zone spawn stays inactive; the existing UASSpawnSubsystem path is used for this match."));
		return;
	}
	SpawnDefinition = Definition;
	MapDefinition = Map;
	Random.GenerateNewSeed();

	// 맵을 스트리밍하지 않아 첫 낮 활성화 전에 모든 구역 액터가 로드된다고 가정한다. 이후 로드된 구역은 수집하지 않는다.
	GatherCamps();
	const UGameInstance* Instance = GetWorld()->GetGameInstance();
	const UASLoadingFlowSubsystem* Loading = Instance ? Instance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
	if (!Loading || !Loading->GetPreparedMassConfigs(*GetWorld())) PreloadNightWaves();
}

void UASZoneSpawnSubsystem::HandleDayStarted(int32 Day)
{
	if (!bActivationAttempted)
	{
		Activate();
	}
	if (!IsActive())
	{
		return;
	}

	StopWave();
	bRunning = true;
	SettleCampDeaths();
	if (bWasNight)
	{
		bWasNight = false;
		ResetCampsAfterNight();
	}
	for (FCamp& Camp : Camps)
	{
		Camp.bDataWarningLogged = false;
	}
	SpawnDueCamps();
	// 낮 길이가 정해졌으므로 남은 재등장 예상 시각을 다시 계산한다.
	bCampMarkersDirty = true;
}

void UASZoneSpawnSubsystem::PreloadNightWaves()
{
	const UDataTable* Table = SpawnDefinition->NightWaveTable;
	if (!Table)
	{
		return;
	}
	TArray<FASZoneNightWaveRow*> Rows;
	Table->GetAllRows(TEXT("PreloadNightWaves"), Rows);
	TArray<FSoftObjectPath> Paths;
	for (const FASZoneNightWaveRow* Row : Rows)
	{
		for (const FASMonsterSpawnGroupUnitEntry& Unit : Row->Units)
		{
			const FSoftObjectPath Path = Unit.GetSpawnAssetPath();
			if (Unit.Count > 0 && !Path.IsNull())
			{
				Paths.AddUnique(Path);
			}
		}
	}
	// 로드가 덜 끝난 채 밤이 오면 BuildWaveUnits의 LoadSynchronous가 남은 부분만 기다린다.
	if (!Paths.IsEmpty())
	{
		WavePreloadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths);
	}
}

void UASZoneSpawnSubsystem::HandleNightStarted(int32 Day)
{
	// 이미 밤으로 바뀐 뒤라, 아직 정산하지 않은 사망은 낮에 일어난 것으로 처리한다.
	SettleCampDeathsInternal(false);
	if (!IsActive())
	{
		return;
	}
	StopWave();
	bRunning = true;
	bWasNight = true;
	// 밤 길이가 정해졌으므로 밤에 걸린 재등장 예상 시각을 다시 계산한다.
	bCampMarkersDirty = true;
	if (const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>())
	{
		WavePlayerCount = GameState->PlayerArray.Num();
	}
	CarryOverExistingMonsters();
	GetWorld()->GetTimerManager().SetTimer(CampWakeTimer, this, &UASZoneSpawnSubsystem::CheckCampWake, 0.5f, true);
	CheckCampWake();

	const FASZoneNightWaveRow* Wave = ASMapDayRows::FindForDay<FASZoneNightWaveRow>(SpawnDefinition->NightWaveTable, Day);
	if (!Wave)
	{
		return;
	}
	BuildWaveUnits(*Wave);
	if (WaveUnits.IsEmpty())
	{
		return;
	}
	Shuffle(WaveUnits, Random);
	WaveReleaseCount = Wave->ReleaseCount;
	WaveRoundsRemaining = WaveReleaseCount;
	GetWorld()->GetTimerManager().SetTimer(WaveSpawnTimer, this, &UASZoneSpawnSubsystem::SpawnWaveTick,
		Wave->IntervalSeconds, true, Wave->FirstSpawnDelay);
}

void UASZoneSpawnSubsystem::CarryOverExistingMonsters()
{
	WavePack.Members.RemoveAll([this](const FPackMember& Member)
	{
		return !IsMemberAlive(Member);
	});

	int32 ExistingCount = 0;
	// WavePack에 없는 Mass 소환수도 처치 수에 포함되므로 살아 있는 관리 Mass 전체를 이월한다.
	// 위에서 생존을 확인한 WavePack에서는 Actor만 세어 Mass를 중복 집계하지 않는다.
	// 이 시스템이 만들지 않은 Actor 몬스터(레벨 배치 등)는 이월 대상이 아니다. 지금 맵에는 없다고 가정한다.
	for (const FPackMember& Member : WavePack.Members)
	{
		ExistingCount += Member.Entity.IsSet() ? 0 : 1;
	}
	if (UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
	{
		const int32 MassCount = Mass->SetManagedMonsterWorldBehavior(EASMassMonsterWorldBehavior::NightAssault);
		// 캠프 구성원은 깨어날 때까지 구역을 지킨다.
		TArray<FMassEntityHandle> CampHandles;
		for (const FCamp& Camp : Camps)
		{
			for (const FPackMember& Member : Camp.Pack.Members)
			{
				if (Member.Entity.IsSet() && IsMemberAlive(Member))
				{
					CampHandles.Add(Member.Entity);
				}
			}
		}
		Mass->SetMonstersWorldBehavior(CampHandles, EASMassMonsterWorldBehavior::DayTerritory);
		// 전환이 거절되어 0이 반환된 경우에도 캠프 차감이 Actor 수를 깎지 않게 한다.
		ExistingCount += FMath::Max(0, MassCount - CampHandles.Num());
	}
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(ExistingCount);
	}
}

void UASZoneSpawnSubsystem::CheckCampWake()
{
	if (!IsActive() || !IsNight())
	{
		return;
	}

	const TArray<FVector> Players = GetLivingPlayerLocations();
	if (Players.IsEmpty())
	{
		return;
	}

	for (FCamp& Camp : Camps)
	{
		if (!Camp.bAwakened && HasLivingMembers(Camp.Pack)
			&& !ASSpawnRules::CollectNightCandidatePoints(MakeArrayView(&Camp.Anchor, 1), Players,
				SpawnDefinition->NightCircleRadius, [](const FVector&) { return false; }).IsEmpty())
		{
			WakeCamp(Camp);
		}
	}
}

void UASZoneSpawnSubsystem::WakeCamp(FCamp& Camp)
{
	TArray<FMassEntityHandle> Handles;
	TArray<TWeakObjectPtr<AASMonsterCharacter>> Actors;
	for (FPackMember& Member : Camp.Pack.Members)
	{
		if (!IsMemberAlive(Member))
		{
			continue;
		}
		Member.bCountedInWave = true;
		if (Member.Entity.IsSet())
		{
			Handles.Add(Member.Entity);
		}
		else
		{
			Actors.Add(Member.Actor);
		}
	}

	const int32 LivingCount = Handles.Num() + Actors.Num();
	if (LivingCount == 0)
	{
		return;
	}
	Camp.bAwakened = true;
	Camp.bChasedAtNight = true;
	bCampMarkersDirty = true;
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(LivingCount);
	}
	const AASMapZone* Zone = Camp.Zone.Get();
	const FName ZoneId = Zone ? Zone->GetZoneId() : NAME_None;
	UE_LOG(LogApocalypseSurvival, Log, TEXT("[ZoneSpawn] Camp %s#%d woke at night with %d monster(s)."),
		*ZoneId.ToString(), Camp.CampId, LivingCount);

	if (UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
	{
		Mass->SetMonstersWorldBehavior(Handles, EASMassMonsterWorldBehavior::NightAssault);
	}
	for (const TWeakObjectPtr<AASMonsterCharacter>& Actor : Actors)
	{
		if (AASMonsterCharacter* Monster = Actor.Get())
		{
			Monster->SetDeferNightAggression(false);
			if (AASMonsterAIController* Controller = Cast<AASMonsterAIController>(Monster->GetController()))
			{
				Controller->WakeForNight();
			}
		}
	}
}

void UASZoneSpawnSubsystem::BuildWaveUnits(const FASZoneNightWaveRow& Wave)
{
	for (const FASMonsterSpawnGroupUnitEntry& Unit : Wave.Units)
	{
		// 에셋이 없는 몹이 대기열에서 매번 실패해 웨이브 전체를 멈추지 않도록 밤 시작에 미리 뺀다.
		if (Unit.Count > 0 && !IsUnitSpawnable(Unit))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] NightWaveTable Day %d has a unit without a loadable monster class or a valid Mass config (AS Mass Monster Trait); it is skipped."),
				Wave.Day);
			continue;
		}
		for (int32 Index = 0; Index < Unit.Count; ++Index)
		{
			FASMonsterSpawnGroupUnitEntry& WaveUnit = WaveUnits.Add_GetRef(Unit);
			WaveUnit.Count = 1;
			// 웨이브는 고정 오프셋 없이 지점 주변에 산개한다.
			WaveUnit.LocalOffsets.Reset();
		}
	}
}

void UASZoneSpawnSubsystem::StopWave()
{
	GetWorld()->GetTimerManager().ClearTimer(WaveSpawnTimer);
	GetWorld()->GetTimerManager().ClearTimer(CampWakeTimer);
	WaveUnits.Reset();
	WaveUnitIndex = 0;
	WaveReleaseCount = 0;
	WaveRoundsRemaining = 0;
	WavePendingRounds = 0;
	WaveRetryTicksRemaining = 0;
	WaveFailedUnits = 0;
	WavePlayerCount = 0;
	WaveQuotaRemaining = 0.0;
	WavePointAccumulators.Reset();
}

void UASZoneSpawnSubsystem::HandleNightEnded()
{
	StopWave();
	SettleCampDeaths();
	bCampMarkersDirty = true;
}

bool UASZoneSpawnSubsystem::IsNightSpawnFinished() const
{
	return !IsActive() || (WaveRoundsRemaining == 0 && WavePendingRounds == 0 && WaveRetryTicksRemaining == 0);
}

void UASZoneSpawnSubsystem::SpawnWaveTick()
{
	if (!IsActive() || !IsNight() || WaveUnits.IsEmpty())
	{
		StopWave();
		return;
	}
	const bool bRetryTick = WaveRetryTicksRemaining > 0;
	// 예정 회차가 끝난 뒤의 재시도는 새 몫을 더하지 않는다.
	if (WaveRoundsRemaining > 0)
	{
		--WaveRoundsRemaining;
		++WavePendingRounds;
	}
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	TArray<FCandidate> Candidates;
	if (MapWorld)
	{
		const TArray<FVector> Players = GetLivingPlayerLocations();
		// 밤 시작 뒤 죽거나 나간 인원은 모든 지점을 덮는다고 봐서, 사망만으로 흩어짐 증가가 생기지 않게 한다.
		const int32 AbsentPlayers = FMath::Max(0, WavePlayerCount - Players.Num());
		for (AASMapZone* Zone : MapWorld->GetZones())
		{
			const TArray<FTransform> Points = Zone->GetSpawnTransforms();
			TArray<int32> Coverage;
			const TArray<int32> PointIndices = ASSpawnRules::CollectNightCandidatePoints(Points, Players,
				SpawnDefinition->NightCircleRadius, [this](const FVector& Location) { return IsSeen(Location); }, &Coverage);
			for (int32 Index = 0; Index < PointIndices.Num(); ++Index)
			{
				const int32 PointIndex = PointIndices[Index];
				Candidates.Add({ Zone, PointIndex, Points[PointIndex], Coverage[Index] + AbsentPlayers });
			}
		}
	}
	if (Candidates.IsEmpty())
	{
		if (WaveRoundsRemaining == 0)
		{
			// 마지막 예정 회차 뒤에는 후보가 없어도 재시도 횟수를 제한한다.
			FinishWaveTick(WaveFailedUnits, bRetryTick);
		}
		return;
	}
	Shuffle(Candidates, Random);
	TArray<FCandidate> QuotaCandidates;
	const TArray<int32> DueCounts = ComputeWaveQuotas(Candidates, QuotaCandidates);
	int32 Spawned = 0;
	int32 FailedUnits = 0;
	for (int32 QuotaIndex = 0; QuotaIndex < QuotaCandidates.Num(); ++QuotaIndex)
	{
		const FCandidate& Candidate = QuotaCandidates[QuotaIndex];
		// 위 반복이 끝난 뒤에는 맵에 추가하지 않으므로 참조가 유지된다.
		double& Accumulator = WavePointAccumulators.FindChecked(Candidate.Zone).FindChecked(Candidate.PointIndex);
		TArray<FVector> UsedLocations;
		for (int32 Due = DueCounts[QuotaIndex]; Due > 0; --Due)
		{
			if (WaveUnitIndex == WaveUnits.Num())
			{
				Shuffle(WaveUnits, Random);
				WaveUnitIndex = 0;
			}
			FSpawnPack Pack = SpawnUnits(MakeArrayView(&WaveUnits[WaveUnitIndex], 1),
				Candidate.Transform, Candidate.Zone->GetSpawnSettings(), EPackRole::Wave, &UsedLocations);
			if (Pack.Members.IsEmpty())
			{
				// 실패한 수량과 유닛 순서를 보존하고 다음 틱에서 다시 배치한다.
				FailedUnits += Due;
				break;
			}
			++WaveUnitIndex;
			Accumulator -= Pack.Members.Num();
			WaveQuotaRemaining -= Pack.Members.Num();
			Spawned += Pack.Members.Num();
			WavePack.Members.Append(MoveTemp(Pack.Members));
		}
	}
	WavePendingRounds = 0;
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(Spawned);
	}
	FinishWaveTick(FailedUnits, bRetryTick);
}

void UASZoneSpawnSubsystem::FinishWaveTick(int32 FailedUnits, bool bRetryTick)
{
	WaveFailedUnits = FailedUnits;
	if (WaveRoundsRemaining == 0)
	{
		if (FailedUnits == 0 && WavePendingRounds == 0)
		{
			WaveRetryTicksRemaining = 0;
		}
		else if (bRetryTick)
		{
			--WaveRetryTicksRemaining;
		}
		else
		{
			WaveRetryTicksRemaining = MaxWaveRetryTicks;
		}
		if (WaveRetryTicksRemaining == 0 && (FailedUnits > 0 || WavePendingRounds > 0))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Night wave retry limit reached; abandoning %d failed unit(s) and %d pending round(s)."),
				FailedUnits, WavePendingRounds);
			WaveFailedUnits = 0;
			WavePendingRounds = 0;
			WaveQuotaRemaining = 0.0;
			WavePointAccumulators.Reset();
		}
	}
	if (IsNightSpawnFinished())
	{
		// 소수 잔량은 추가 회차를 만들지 않는다.
		GetWorld()->GetTimerManager().ClearTimer(WaveSpawnTimer);
		// 처치 이벤트는 이미 끝났을 수 있으므로 마지막 회차 뒤 조기 종료를 직접 다시 확인한다.
		if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
		{
			GameMode->TryEndNightEarly();
		}
	}
}

TArray<int32> UASZoneSpawnSubsystem::ComputeWaveQuotas(const TArray<FCandidate>& Candidates, TArray<FCandidate>& QuotaCandidates)
{
	// 전체 후보 수로 몫을 나누고, 겹침으로 줄어든 몫은 다른 지점에 나누지 않는다.
	TArray<double> Accumulators;
	for (const FCandidate& Candidate : Candidates)
	{
		int32 Danger;
		if (!GetZoneDanger(Candidate.Zone->GetZoneId(), Danger))
		{
			continue;
		}
		double& Accumulator = WavePointAccumulators.FindOrAdd(Candidate.Zone).FindOrAdd(Candidate.PointIndex);
		const double Quota = ASSpawnRules::GetNightPointQuota(WaveUnits.Num(), SpawnDefinition->GetNightPlayerMultiplier(WavePlayerCount), Candidates.Num(),
			WaveReleaseCount, MapDefinition->GetNightSpawnMultiplier(Danger), SpawnDefinition->GetNightOverlapWeight(Candidate.Coverage)) * WavePendingRounds;
		Accumulator += Quota;
		WaveQuotaRemaining += Quota;
		QuotaCandidates.Add(Candidate);
		Accumulators.Add(Accumulator);
	}
	return ASSpawnRules::AllocateWholeUnits(Accumulators, ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining));
}

void UASZoneSpawnSubsystem::StopAll()
{
	if (!IsActive())
	{
		return;
	}
	bRunning = false;
	bWasNight = false;
	StopWave();
	for (FCamp& Camp : Camps)
	{
		Camp.SpawnAt = -1.0;
		Camp.bAwakened = false;
	}
	// 취소된 재등장 시각이 지도에 남지 않게 한다.
	bCampMarkersDirty = true;
}

void UASZoneSpawnSubsystem::Tick(float DeltaTime)
{
	if (!IsActive())
	{
		return;
	}
	SettleCampDeaths();
	SpawnDueCamps();
	if (bCampMarkersDirty)
	{
		PublishCampMarkers();
	}
}

void UASZoneSpawnSubsystem::PublishCampMarkers()
{
	bCampMarkersDirty = false;
	UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	if (!State || !GameState)
	{
		return;
	}
	const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	const double Now = GameState->GetServerWorldTimeSeconds();
	const double PhaseEnd = Now + GameState->GetPhaseRemainingTime();
	const bool bDay = IsDay();
	const int32 Day = GameState->GetCurrentDay();
	// 다음 낮은 항상 다음 날짜이고, 다음 밤은 지금이 낮이면 같은 날짜, 밤이면 다음 날짜의 밤이다.
	const double DayDuration = GameMode ? GameMode->GetDayDuration(Day + 1) : 0.0;
	const double NightDuration = GameMode ? GameMode->GetNightDuration(bDay ? Day : Day + 1) : 0.0;
	TArray<FASCampMarkerState> Markers;
	Markers.Reserve(Camps.Num());
	for (const FCamp& Camp : Camps)
	{
		const AASMapZone* Zone = Camp.Zone.Get();
		if (!Zone)
		{
			continue;
		}
		FASCampMarkerState& Marker = Markers.AddDefaulted_GetRef();
		Marker.ZoneId = Zone->GetZoneId();
		Marker.CampId = Camp.CampId;
		Marker.Location = Camp.Anchor.GetLocation();
		const bool bHasLivingMembers = HasLivingMembers(Camp.Pack);
		Marker.bAwakened = Camp.bAwakened && bHasLivingMembers;
		if (Camp.SpawnAt >= 0.0 && !bHasLivingMembers)
		{
			// 낮/밤이 아닌 단계(준비, 종료)에서는 예정 시각을 그대로 보여 준다.
			const double At = bDay || IsNight()
				? ASSpawnRules::EstimateCampRespawnTime(Camp.SpawnAt, Now, bDay, PhaseEnd, DayDuration, NightDuration)
				: Camp.SpawnAt;
			Marker.RespawnServerTime = FMath::Max(static_cast<float>(At), UE_KINDA_SMALL_NUMBER);
		}
	}
	State->ServerWriteCampMarkers(Markers);
}

bool UASZoneSpawnSubsystem::IsDay() const
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	return GameState && GameState->GetCurrentPhase() == EGamePhase::Day;
}

bool UASZoneSpawnSubsystem::IsNight() const
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	return GameState && GameState->GetCurrentPhase() == EGamePhase::Night;
}

bool UASZoneSpawnSubsystem::IsSeen(const FVector& Location) const
{
	const UASVisionWorldSubsystem* Vision = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* Manager = Vision ? Vision->GetFogOfWarManager() : nullptr;
	if (!Manager)
	{
		return false;
	}
	// 리슨 서버/스탠드얼론 전용: 호스트의 로컬 팀 마스크는 같은 팀의 모든 시야 소스를 합친다.
	// 시야 경계에서 몬스터가 갑자기 나타나지 않도록 버퍼 여유를 의도적으로 둔다.
	return Manager->IsLocationSeenForSpawning(Location);
}

bool UASZoneSpawnSubsystem::IsUnitSpawnable(const FASMonsterSpawnGroupUnitEntry& Unit) const
{
	if (Unit.SpawnBackend == EASMonsterSpawnBackend::Mass)
	{
		UMassEntityConfigAsset* Config = Unit.MassEntityConfig.LoadSynchronous();
		if (!Config || !GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
		{
			return false;
		}
		// UASMassMonsterSubsystem::SpawnMonsters와 같은 조건으로, 거절될 설정이 웨이브 대기열을 막지 않게 한다.
		const FMassEntityTemplate& Template = Config->GetOrCreateEntityTemplate(*GetWorld());
		const FMassElementBitSet& Elements = Template.GetCompositionDescriptor().GetElementsBitSet();
		return Template.IsValid() && Elements.Contains<FTransformFragment>()
			&& Elements.Contains<FASMassMonsterHomeFragment>() && Elements.Contains<FASMassMonsterBehaviorFragment>();
	}
	const UClass* MonsterClass = Unit.MonsterClass.LoadSynchronous();
	return MonsterClass && !MonsterClass->HasAnyClassFlags(CLASS_Abstract);
}

bool UASZoneSpawnSubsystem::GetZoneDanger(FName ZoneId, int32& OutDanger) const
{
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	FASZoneRuntimeState ZoneState;
	if (!State || !State->GetZoneState(ZoneId, ZoneState))
	{
		return false;
	}
	OutDanger = ZoneState.DangerLevel;
	return true;
}

TArray<FVector> UASZoneSpawnSubsystem::GetLivingPlayerLocations() const
{
	TArray<const APawn*> Pawns;
	ASMapAbilityUtils::GetLivingPlayerPawns(GetWorld(), Pawns);
	TArray<FVector> Locations;
	for (const APawn* Pawn : Pawns)
	{
		Locations.Add(Pawn->GetActorLocation());
	}
	return Locations;
}

bool UASZoneSpawnSubsystem::IsMemberAlive(const FPackMember& Member) const
{
	if (!Member.Entity.IsSet())
	{
		const AASMonsterCharacter* Monster = Member.Actor.Get();
		return IsValid(Monster) && !Monster->IsActorBeingDestroyed() && !Monster->IsDead();
	}

	const UMassEntitySubsystem* Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!Mass)
	{
		return false;
	}
	const FMassEntityManager& Manager = Mass->GetEntityManager();
	if (!Manager.IsEntityValid(Member.Entity))
	{
		return false;
	}
	const FASMassMonsterHealthFragment* Health = Manager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Member.Entity);
	return Health && Health->CurrentHealth > 0.0f && Manager.GetFragmentDataPtr<FTransformFragment>(Member.Entity);
}

bool UASZoneSpawnSubsystem::IsMassDeathPending(const FPackMember& Member) const
{
	const UMassEntitySubsystem* Mass = Member.Entity.IsSet()
		? GetWorld()->GetSubsystem<UMassEntitySubsystem>() : nullptr;
	if (!Mass || !Mass->GetEntityManager().IsEntityValid(Member.Entity))
	{
		return false;
	}
	const FASMassMonsterHealthFragment* Health = Mass->GetEntityManager().GetFragmentDataPtr<FASMassMonsterHealthFragment>(Member.Entity);
	return Health && Health->CurrentHealth <= 0.0f && !Health->bDeathTimerStarted;
}

bool UASZoneSpawnSubsystem::HasLivingMembers(const FSpawnPack& Pack) const
{
	for (const FPackMember& Member : Pack.Members)
	{
		if (IsMemberAlive(Member))
		{
			return true;
		}
	}
	return false;
}

UASZoneSpawnSubsystem::FSpawnPack UASZoneSpawnSubsystem::SpawnUnits(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units,
	const FTransform& Anchor, const FASZoneSpawnSettings& Settings, EPackRole Role,
	TArray<FVector>* BatchLocations)
{
	FSpawnPack Pack;
	UWorld* World = GetWorld();
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (Role == EPackRole::Wave && !NavSys)
	{
		return Pack;
	}
	UASMassMonsterSubsystem* Mass = World->GetSubsystem<UASMassMonsterSubsystem>();
	TArray<FVector> LocalLocations;
	TArray<FVector>& UsedLocations = BatchLocations ? *BatchLocations : LocalLocations;
	struct FResolvedUnit
	{
		const FASMonsterSpawnGroupUnitEntry* Unit = nullptr;
		UMassEntityConfigAsset* Config = nullptr;
		TSubclassOf<AASMonsterCharacter> MonsterClass;
		TMap<int32, FVector> FixedLocations;
		/** 투영에 실패한 슬롯의 원래 위치. 산개도 실패하면(내비게이션 준비 전 등) 여기에 둔다. */
		TMap<int32, FVector> UnprojectedLocations;
	};
	TArray<FResolvedUnit> ResolvedUnits;
	// 모든 유닛의 고정 위치를 먼저 예약해 앞선 유닛의 산개도 이 위치들을 피하게 한다.
	for (const FASMonsterSpawnGroupUnitEntry& Unit : Units)
	{
		if (Unit.Count <= 0)
		{
			continue;
		}
		const bool bMass = Unit.SpawnBackend == EASMonsterSpawnBackend::Mass;
		UMassEntityConfigAsset* Config = bMass ? Unit.MassEntityConfig.LoadSynchronous() : nullptr;
		const TSubclassOf<AASMonsterCharacter> MonsterClass = bMass ? nullptr : Unit.MonsterClass.LoadSynchronous();
		if ((bMass && (!Config || !Mass)) || (!bMass && !MonsterClass))
		{
			LogSpawnFailure(Role == EPackRole::Camp, TEXT("[ZoneSpawn] Unavailable monster class or Mass config/subsystem."));
			continue;
		}

		FResolvedUnit& Resolved = ResolvedUnits.AddDefaulted_GetRef();
		Resolved.Unit = &Unit;
		Resolved.Config = Config;
		Resolved.MonsterClass = MonsterClass;
		if (Role == EPackRole::Camp)
		{
			ReserveFixedLocations(Unit, Anchor, NavSys, Resolved.FixedLocations, Resolved.UnprojectedLocations, UsedLocations);
		}
	}

	// 고정 위치 예약을 모두 마친 뒤 유닛을 생성한다.
	for (const FResolvedUnit& Resolved : ResolvedUnits)
	{
		const FASMonsterSpawnGroupUnitEntry& Unit = *Resolved.Unit;
		const bool bMass = Unit.SpawnBackend == EASMonsterSpawnBackend::Mass;
		UMassEntityConfigAsset* Config = Resolved.Config;
		const TSubclassOf<AASMonsterCharacter> MonsterClass = Resolved.MonsterClass;
		TArray<FTransform> MassTransforms;
		for (int32 Index = 0; Index < Unit.Count; ++Index)
		{
			FVector Location;
			const FVector* Unprojected = Resolved.UnprojectedLocations.Find(Index);
			if (const FVector* FixedLocation = Resolved.FixedLocations.Find(Index))
			{
				Location = *FixedLocation;
			}
			// 내비게이션이 없으면 산개가 검증되지 않으므로 고정 슬롯은 원래 위치를 쓴다.
			else if ((!Unprojected || NavSys) && FindScatterLocation(Anchor, Settings, Role, UsedLocations, NavSys, Location))
			{
				UsedLocations.Add(Location);
			}
			else if (Unprojected)
			{
				Location = *Unprojected;
				UsedLocations.Add(Location);
			}
			else
			{
				continue;
			}
			const FTransform Transform(Anchor.GetRotation(), Location);
			if (bMass)
			{
				MassTransforms.Add(Transform);
			}
			else
			{
				SpawnActorUnit(MonsterClass, Transform, Settings, Role, Pack);
			}
		}
		if (!MassTransforms.IsEmpty())
		{
			SpawnMassUnits(*Config, MassTransforms, Settings, Role, Pack);
		}
	}
	return Pack;
}

void UASZoneSpawnSubsystem::ReserveFixedLocations(const FASMonsterSpawnGroupUnitEntry& Unit, const FTransform& Anchor,
	const UNavigationSystemV1* NavSys, TMap<int32, FVector>& FixedLocations, TMap<int32, FVector>& UnprojectedLocations,
	TArray<FVector>& UsedLocations)
{
	for (int32 Index = 0; Index < FMath::Min(Unit.Count, Unit.LocalOffsets.Num()); ++Index)
	{
		const FVector Location = Anchor.TransformPosition(Unit.LocalOffsets[Index]);
		FNavLocation Projected;
		// 투영에 실패한 슬롯은 유닛 생성 시 산개 위치를 찾고, 산개도 실패하면 원래 위치를 쓴다.
		if (NavSys && NavSys->ProjectPointToNavigation(Location, Projected,
			FVector(NavProjectionExtentXY, NavProjectionExtentXY, NavProjectionExtentZ)))
		{
			FixedLocations.Add(Index, Projected.Location);
			UsedLocations.Add(Projected.Location);
		}
		else
		{
			UnprojectedLocations.Add(Index, Location);
		}
	}
}

bool UASZoneSpawnSubsystem::FindScatterLocation(const FTransform& Anchor, const FASZoneSpawnSettings& Settings, EPackRole Role,
	const TArray<FVector>& UsedLocations, const UNavigationSystemV1* NavSys, FVector& OutLocation)
{
	const float MinSpacing = FMath::Max(0.0f, Settings.MinSpawnSpacing);
	float BestNearestDistance = -1.0f;
	bool bFound = false;
	for (int32 Attempt = 0; Attempt < ScatterAttemptCount; ++Attempt)
	{
		const float Radius = FMath::Max(0.0f, Settings.ScatterRadius) * FMath::Sqrt(Random.FRand());
		const float Angle = 2.0f * PI * Random.FRand();
		FVector Location = Anchor.GetLocation() + FVector(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), 0.0f);
		if (NavSys)
		{
			FNavLocation Projected;
			if (!NavSys->ProjectPointToNavigation(Location, Projected, FVector(NavProjectionExtentXY, NavProjectionExtentXY, NavProjectionExtentZ)))
			{
				continue;
			}
			Location = Projected.Location;
		}
		if (Role == EPackRole::Wave && IsSeen(Location))
		{
			continue;
		}
		float NearestDistance = TNumericLimits<float>::Max();
		for (const FVector& Used : UsedLocations)
		{
			NearestDistance = FMath::Min(NearestDistance, static_cast<float>(FVector::Dist2D(Location, Used)));
		}
		if (NearestDistance > BestNearestDistance)
		{
			BestNearestDistance = NearestDistance;
			OutLocation = Location;
			bFound = true;
		}
		if (NearestDistance >= MinSpacing)
		{
			break;
		}
	}
	// 캠프는 간격이 모자라도 가장 먼 자리를 쓴다. 웨이브는 다음 회차로 미룬다.
	return bFound && (Role != EPackRole::Wave || BestNearestDistance >= MinSpacing);
}

void UASZoneSpawnSubsystem::SpawnActorUnit(TSubclassOf<AASMonsterCharacter> MonsterClass, const FTransform& Transform,
	const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack)
{
	AASMonsterCharacter* Monster = GetWorld()->SpawnActorDeferred<AASMonsterCharacter>(MonsterClass,
		Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Monster)
	{
		return;
	}
	const FASMassMonsterHomeSettings& Home = Settings.Home;
	Monster->SetDayBehavior(Role == EPackRole::Wave ? EASMonsterDayBehavior::NightOnly : EASMonsterDayBehavior::ProximityAggro);
	if (Role == EPackRole::Camp)
	{
		Monster->SetDeferNightAggression(true);
		Monster->ConfigureSpawnHome(Transform.GetLocation(), Home.LeashRadius, Home.ReturnAcceptanceRadius,
			Home.ReturnHealthPercentPerSecond, Home.DetectionRadius, Home.LoseTargetRadius,
			Home.ReturnMoveSpeedMultiplier);
	}
	Monster->FinishSpawning(Transform);
	// 충돌 보정으로 밀려 시야 안에 들어간 웨이브 Actor는 바로 지운다.
	if (Role == EPackRole::Wave && IsSeen(Monster->GetActorLocation()))
	{
		Monster->Destroy();
		return;
	}
	// 스폰 테이블에서 Actor로 나오는 몬스터는 정예다. 시야 컴포넌트는 안개 매니저가 스폰 때 자동으로 붙인다.
	if (UASVisibilityComponent* Visibility = Monster->FindComponentByClass<UASVisibilityComponent>())
	{
		Visibility->SetMarkerType(EASMapMarkerType::Elite);
	}
	AddPackMember(Pack, Monster, FMassEntityHandle());
}

void UASZoneSpawnSubsystem::SpawnMassUnits(UMassEntityConfigAsset& Config, TConstArrayView<FTransform> Transforms,
	const FASZoneSpawnSettings& Settings, EPackRole Role, FSpawnPack& Pack)
{
	UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>();
	TArray<FMassEntityHandle> Entities;
	const FASMassMonsterSpawnResult Result = Mass->SpawnMonsters(Config, Transforms,
		Role == EPackRole::Wave ? EASMassMonsterWorldBehavior::NightAssault : EASMassMonsterWorldBehavior::DayTerritory, Entities);
	if (!Result.IsSuccess())
	{
		LogSpawnFailure(Role == EPackRole::Camp, FString::Printf(TEXT("[ZoneSpawn] Mass spawn failed: %s"), *Result.ErrorMessage));
	}
	if (Role != EPackRole::Wave)
	{
		Mass->ConfigureMonsterHomes(Entities, Settings.Home);
	}
	for (const FMassEntityHandle Entity : Entities)
	{
		AddPackMember(Pack, nullptr, Entity);
	}
}

void UASZoneSpawnSubsystem::AddPackMember(FSpawnPack& Pack, AASMonsterCharacter* Actor, FMassEntityHandle Entity) const
{
	FPackMember& Member = Pack.Members.AddDefaulted_GetRef();
	Member.Actor = Actor;
	Member.Entity = Entity;
	// 생성 직후 이미 죽은 개체는 정산 대상에서 뺀다.
	Member.bDeathHandled = !IsMemberAlive(Member);
}

void UASZoneSpawnSubsystem::GatherCamps()
{
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld)
	{
		return;
	}
	for (AASMapZone* Zone : MapWorld->GetZones())
	{
		const TArray<FASZoneSpawnPointEntry> Points = Zone->GetSpawnPointEntries();
		if (!Zone->GetCampTable() && !Points.ContainsByPredicate([](const FASZoneSpawnPointEntry& Point) { return Point.CampId > 0; }))
		{
			continue;
		}
		TArray<FString> Warnings;
		const bool bValidTable = Zone->ValidateCampTable(Warnings);
		for (const FString& Warning : Warnings)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] %s"), *Warning);
		}
		if (!bValidTable)
		{
			continue;
		}
		TArray<FASZoneCampRow*> Rows;
		Zone->GetCampTable()->GetAllRows(TEXT("ZoneSpawnCamps"), Rows);
		// 매치 도중 테이블 재임포트가 발생해도 후보와 생성 당시 재생성 주기를 보존한다.
		TSet<int32> CampIds;
		for (const FASZoneSpawnPointEntry& Point : Points)
		{
			if (Point.CampId <= 0 || CampIds.Contains(Point.CampId))
			{
				// 음수는 일반 지점처럼 취급하고, 중복 번호는 첫 지점만 캠프로 사용한다.
				continue;
			}
			CampIds.Add(Point.CampId);
			FCamp Camp;
			Camp.Zone = Zone;
			Camp.CampId = Point.CampId;
			Camp.Anchor = Point.Transform;
			Camp.SpawnAt = GetWorld()->GetTimeSeconds();
			for (const FASZoneCampRow* Row : Rows)
			{
				if (Row->CampId == Point.CampId)
				{
					Camp.Rows.Add(*Row);
				}
			}
			if (Camp.Rows.IsEmpty())
			{
				// 활성화 시 한 번만 경고하고 이 캠프는 등록하지 않는다.
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Zone '%s': CampId %d has no CampTable row."),
					*Zone->GetZoneId().ToString(), Point.CampId);
				continue;
			}
			Camps.Add(MoveTemp(Camp));
		}
	}
}

void UASZoneSpawnSubsystem::ResetCampsAfterNight()
{
	const double Now = GetWorld()->GetTimeSeconds();
	TArray<FPackMember> MembersToRemove;
	for (FCamp& Camp : Camps)
	{
		if (Camp.bAwakened)
		{
			for (FPackMember& Member : Camp.Pack.Members)
			{
				if (!Member.bDeathHandled && IsMemberAlive(Member))
				{
					WavePack.Members.Add(MoveTemp(Member));
				}
			}
			Camp.Pack.Members.Reset();
			Camp.bAwakened = false;
			Camp.SpawnAt = Now + SpawnDefinition->AwakenedCampRespawnSeconds;
		}
		else if (HasLivingMembers(Camp.Pack))
		{
			MembersToRemove.Append(MoveTemp(Camp.Pack.Members));
			Camp.bChasedAtNight = false;
			Camp.SpawnAt = Now;
		}
	}

	// 캠프에서 분리한 뒤 제거해야 전멸로 정산되지 않는다.
	TArray<FMassEntityHandle> Handles;
	for (const FPackMember& Member : MembersToRemove)
	{
		if (!IsMemberAlive(Member))
		{
			continue;
		}
		if (Member.Entity.IsSet())
		{
			Handles.Add(Member.Entity);
		}
		else if (AASMonsterCharacter* Monster = Member.Actor.Get())
		{
			Monster->Destroy();
		}
	}
	if (UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
	{
		Mass->DestroyMonsters(Handles);
	}
}

void UASZoneSpawnSubsystem::SpawnDueCamps()
{
	if (!bRunning || !IsDay())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	for (FCamp& Camp : Camps)
	{
		AASMapZone* Zone = Camp.Zone.Get();
		if (Camp.SpawnAt < 0.0 || Now < Camp.SpawnAt || !Zone || HasLivingMembers(Camp.Pack))
		{
			continue;
		}
		// 사망 처리 대기 중인 Mass 구성원을 덮어쓰면 밤 처치 보정이 누락된다.
		if (Camp.Pack.Members.ContainsByPredicate([](const FPackMember& Member) { return !Member.bDeathHandled; }))
		{
			continue;
		}
		int32 Danger;
		if (!GetZoneDanger(Zone->GetZoneId(), Danger))
		{
			continue;
		}
		TArray<const FASZoneCampRow*> Candidates;
		TArray<float> Weights;
		for (const FASZoneCampRow& Row : Camp.Rows)
		{
			if (ASSpawnRules::IsDangerInRange(Danger, Row.MinDanger, Row.MaxDanger))
			{
				Candidates.Add(&Row);
				Weights.Add(Row.Weight);
			}
		}
		const int32 Selected = ASSpawnRules::PickWeightedIndex(Weights, Random);
		if (Selected == INDEX_NONE)
		{
			if (!Camp.bDataWarningLogged)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Zone '%s': CampId %d has no positive-weight row for danger %d."),
					*Zone->GetZoneId().ToString(), Camp.CampId, Danger);
				Camp.bDataWarningLogged = true;
			}
			continue;
		}
		const FASZoneCampRow& Row = *Candidates[Selected];
		Camp.RespawnSeconds = Row.RespawnSeconds;
		Camp.bChasedAtNight = false;
		Camp.Pack = SpawnUnits(MakeArrayView(Row.Units), Camp.Anchor,
			Zone->GetSpawnSettings(), EPackRole::Camp);
		// 배치 실패 시 최소 1초 뒤에 재시도한다. 성공한 캠프는 전멸 시점부터 시간을 센다.
		Camp.SpawnAt = Camp.Pack.Members.IsEmpty() ? Now + FMath::Max(Camp.RespawnSeconds, 1.0f) : -1.0;
		bCampMarkersDirty = true;
	}
}

TMap<FName, float> UASZoneSpawnSubsystem::ConsumeCampClearRatios()
{
	// 위험도 단계 전환이 이 서브시스템의 틱보다 먼저 와도 같은 프레임의 전멸을 이번 추첨에 넣는다.
	// 단계 시작 처리와 같게 정산하지 않은 사망은 낮에 일어난 것으로 본다.
	SettleCampDeathsInternal(false);

	TMap<FName, int32> CampCounts;
	for (FCamp& Camp : Camps)
	{
		// 분모는 이번 기간에 정리한 캠프와 구역에 살아 있는 캠프다. 그래야 정리할 수 있던 캠프를 다 정리하면 1이 된다.
		// 생성되지 않았거나 이전에 정리돼 재등장을 기다리는 캠프, 밤에 구역을 떠나 추격 중인 캠프는 뺀다.
		const bool bCounted = Camp.bWipedSinceDraw || (!Camp.bChasedAtNight && HasLivingMembers(Camp.Pack));
		Camp.bWipedSinceDraw = false;
		if (!bCounted)
		{
			continue;
		}
		if (const AASMapZone* Zone = Camp.Zone.Get())
		{
			++CampCounts.FindOrAdd(Zone->GetZoneId());
		}
	}

	TMap<FName, float> ClearRatios;
	for (const TPair<FName, int32>& Pair : CampCounts)
	{
		const float Ratio = static_cast<float>(ZoneCampWipes.FindRef(Pair.Key)) / Pair.Value;
		ClearRatios.Add(Pair.Key, FMath::Min(1.0f, Ratio));
	}
	ZoneCampWipes.Reset();
	return ClearRatios;
}

void UASZoneSpawnSubsystem::SettleCampDeaths()
{
	SettleCampDeathsInternal(IsNight());
}

void UASZoneSpawnSubsystem::SettleCampDeathsInternal(bool bNight)
{
	if (!IsActive())
	{
		return;
	}
	AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	for (FCamp& Camp : Camps)
	{
		// 전멸을 관측한 시각에 예약하고, Mass 사망 정산이 끝날 때까지 생성만 기다린다.
		if (!Camp.Pack.Members.IsEmpty() && !HasLivingMembers(Camp.Pack) && Camp.SpawnAt < 0.0 && bRunning)
		{
			Camp.SpawnAt = GetWorld()->GetTimeSeconds() + Camp.RespawnSeconds;
			// 밤에 전멸한 깨어난 캠프는 낮 시작 + AwakenedCampRespawnSeconds에 나온다. 지도 링도 그 시각으로 보여 준다.
			const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
			if (bNight && Camp.bAwakened && GameState)
			{
				Camp.SpawnAt = GetWorld()->GetTimeSeconds() + GameState->GetPhaseRemainingTime() + SpawnDefinition->AwakenedCampRespawnSeconds;
			}
			// 위험도 하강은 낮에 구역을 지키던 캠프의 전멸만 센다.
			// 밤에 추격을 시작한 캠프는 낮이 되어도 돌아가지 않으므로 다시 생성될 때까지 세지 않는다.
			const AASMapZone* Zone = Camp.Zone.Get();
			if (Zone && !bNight && !Camp.bChasedAtNight)
			{
				++ZoneCampWipes.FindOrAdd(Zone->GetZoneId());
				Camp.bWipedSinceDraw = true;
			}
			bCampMarkersDirty = true;
		}
		for (FPackMember& Member : Camp.Pack.Members)
		{
			if (!Member.bDeathHandled && !IsMemberAlive(Member))
			{
				// 사망 처리기와 같은 시점 기준으로 정산하도록, 아직 처리하지 않은 Mass 사망은 기다린다.
				if (IsMassDeathPending(Member))
				{
					continue;
				}
				Member.bDeathHandled = true;
				if (bNight && GameMode && !Member.bCountedInWave)
				{
					GameMode->ReportWaveSpawned(1);
				}
			}
		}
	}
}
