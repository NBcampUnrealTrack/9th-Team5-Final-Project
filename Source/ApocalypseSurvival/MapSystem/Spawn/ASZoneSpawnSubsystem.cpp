#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"

#include "AbilitySystemComponent.h"
#include "Algo/AnyOf.h"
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
#include "GAS/Attributes/ASHealthAttributeSet.h"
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
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TimerManager.h"

namespace
{
	// 산개 위치 탐색의 최대 시도 횟수.
	constexpr int32 ScatterAttemptCount = 24;
	// 마감 때는 가까운 대체 지점 몇 곳에 나눠 배치한다.
	constexpr int32 FallbackWaveBatchSize = 4;
	// 지점별 간격 탐색 결과를 같은 프레임에 넘기되 한 요청의 크기는 제한한다.
	constexpr int32 MaxWaveMassBatchSize = 128;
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
	GetWorld()->GetTimerManager().ClearTimer(CampWakeTimer);
	CampWakeDeadlineWorldTime = -1.0;
	NextCampObserverCheckAt = -1.0;
	PendingCampMaterializations.Reset();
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
	// GameMode가 웨이브 수를 초기화한 뒤 호출한다.
	if (UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this))
	{
		MapState->ServerWriteNightCampSpawnedCount(0);
	}
	StopWave();
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(CampWakeTimer);
	bRunning = true;
	bWasNight = true;
	// 밤 길이가 정해졌으므로 밤에 걸린 재등장 예상 시각을 다시 계산한다.
	bCampMarkersDirty = true;
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	WavePlayerCount = GameState ? GameState->PlayerArray.Num() : 0;
	const AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	const float NightDuration = GameMode ? GameMode->GetNightDuration(Day) : 0.0f;
	const float StopBeforeEnd = SpawnDefinition->NightSpawnStopBeforeEndSeconds;
	const float DeadlineOffset = FMath::Max(0.0f, NightDuration - StopBeforeEnd);
	// 웨이브가 없는 밤에도 캠프 기상은 스폰 마감까지만 허용한다.
	CampWakeDeadlineWorldTime = NightDuration > 0.0f ? GetWorld()->GetTimeSeconds() + DeadlineOffset : -1.0;
	CarryOverExistingMonsters();
	Timers.SetTimer(CampWakeTimer, this, &UASZoneSpawnSubsystem::CheckCampWake, 0.5f, true);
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
	WaveReleaseCount = ASSpawnRules::CountWaveRounds(NightDuration, StopBeforeEnd, Wave->FirstSpawnDelay, Wave->IntervalSeconds);
	WaveRoundsRemaining = WaveReleaseCount;
	WaveDeadlineWorldTime = GetWorld()->GetTimeSeconds() + DeadlineOffset;
	UE_LOG(LogApocalypseSurvival, Log, TEXT("[ZoneSpawn] Night %d wave: %d unit(s) over %d round(s) every %.0fs, deadline %.0fs."),
		Day, WaveUnits.Num(), WaveReleaseCount, Wave->IntervalSeconds, DeadlineOffset);

	const FTimerDelegate Flush = FTimerDelegate::CreateUObject(this, &UASZoneSpawnSubsystem::FlushWave, false);
	if (DeadlineOffset > 0.0f)
	{
		Timers.SetTimer(WaveDeadlineTimer, Flush, DeadlineOffset, false);
	}
	else
	{
		WaveDeadlineTimer = Timers.SetTimerForNextTick(Flush);
	}
	// 첫 회차가 마감과 겹치면 마감 배치에서 그 몫을 처리한다.
	if (Wave->FirstSpawnDelay < DeadlineOffset)
	{
		Timers.SetTimer(WaveSpawnTimer, this, &UASZoneSpawnSubsystem::SpawnWaveTick,
			Wave->IntervalSeconds, true, Wave->FirstSpawnDelay);
	}
}

void UASZoneSpawnSubsystem::CarryOverExistingMonsters()
{
	WavePack.Members.RemoveAll([this](const FPackMember& Member)
	{
		return !IsMemberAlive(Member);
	});

	int32 ExistingCount = 0;
	int32 ExistingCampCount = 0;
	TArray<FMassEntityHandle> CarriedCampHandles;
	// WavePack에 없는 Mass 소환수도 처치 수에 포함되므로 살아 있는 관리 Mass 전체를 이월한다.
	// 위에서 생존을 확인한 WavePack에서는 Actor만 세어 Mass를 중복 집계하지 않는다.
	// 이 시스템이 만들지 않은 Actor 몬스터(레벨 배치 등)는 이월 대상이 아니다. 지금 맵에는 없다고 가정한다.
	for (const FPackMember& Member : WavePack.Members)
	{
		if (!Member.Entity.IsSet())
		{
			++ExistingCount;
			ExistingCampCount += Member.bFromCamp ? 1 : 0;
		}
		else if (Member.bFromCamp)
		{
			CarriedCampHandles.Add(Member.Entity);
		}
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
		const int32 CarriedMassCount = FMath::Max(0, MassCount - CampHandles.Num());
		ExistingCount += CarriedMassCount;
		// 위에서 생존을 확인한 캠프 출신 Mass는 모두 이월 대상이다.
		ExistingCampCount += FMath::Min(CarriedMassCount, CarriedCampHandles.Num());
	}
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
		const int32 PreviousSpawned = GameState ? GameState->GetWaveSpawnedCount() : 0;
		GameMode->ReportWaveSpawned(ExistingCount);
		const int32 AddedCampCount = GameState
			? FMath::Min(ExistingCampCount, GameState->GetWaveSpawnedCount() - PreviousSpawned) : 0;
		if (AddedCampCount > 0)
		{
			if (UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this))
			{
				MapState->ServerWriteNightCampSpawnedCount(MapState->GetNightCampSpawnedCount() + AddedCampCount);
			}
		}
	}
}

bool UASZoneSpawnSubsystem::IsCampWakeWindowOpen(double Now) const
{
	return CampWakeDeadlineWorldTime < 0.0 || Now < CampWakeDeadlineWorldTime;
}

void UASZoneSpawnSubsystem::CheckCampWake()
{
	if (!IsActive() || !IsNight())
	{
		return;
	}
	if (!IsCampWakeWindowOpen(GetWorld()->GetTimeSeconds()))
	{
		GetWorld()->GetTimerManager().ClearTimer(CampWakeTimer);
		UE_LOG(LogApocalypseSurvival, Log, TEXT("[ZoneSpawn] Camp wake window closed."));
		return;
	}

	const TArray<FVector> Players = GetLivingPlayerLocations();
	if (Players.IsEmpty())
	{
		return;
	}

	const float RadiusSquared = FMath::Square(SpawnDefinition->NightCircleRadius);
	for (FCamp& Camp : Camps)
	{
		if (Camp.State != ECampState::Ready || Camp.Presence != ECampPresence::Materialized || !HasLivingMembers(Camp.Pack))
		{
			continue;
		}
		const FVector Location = Camp.Anchor.GetLocation();
		if (Algo::AnyOf(Players, [&Location, RadiusSquared](const FVector& Player)
		{
			return FVector::DistSquared2D(Location, Player) <= RadiusSquared;
		}))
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
	Camp.State = ECampState::Awakened;
	Camp.bChasedAtNight = true;
	bCampMarkersDirty = true;
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		ReportCampWaveSpawned(*GameMode, LivingCount);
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

void UASZoneSpawnSubsystem::ReportCampWaveSpawned(AASGameMode& GameMode, int32 Count)
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	if (!GameState)
	{
		return;
	}

	const int32 PreviousSpawned = GameState->GetWaveSpawnedCount();
	GameMode.ReportWaveSpawned(Count);
	const int32 Added = GameState->GetWaveSpawnedCount() - PreviousSpawned;
	if (Added > 0)
	{
		if (UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this))
		{
			MapState->ServerWriteNightCampSpawnedCount(MapState->GetNightCampSpawnedCount() + Added);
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
			// Count는 추첨 횟수이고, 무리 크기는 하나의 항목을 배치할 때 정한다.
			WaveUnit.Count = 1;
			// 웨이브는 고정 오프셋 없이 지점 주변에 산개한다.
			WaveUnit.LocalOffsets.Reset();
		}
	}
}

void UASZoneSpawnSubsystem::StopWave()
{
	FTimerManager& Timers = GetWorld()->GetTimerManager();
	Timers.ClearTimer(WaveSpawnTimer);
	Timers.ClearTimer(WaveDeadlineTimer);
	WaveDeadlineWorldTime = -1.0;
	WaveUnits.Reset();
	WaveUnitIndex = 0;
	WaveReleaseCount = 0;
	WaveRoundsRemaining = 0;
	WavePendingRounds = 0;
	WavePlayerCount = 0;
	WaveQuotaRemaining = 0.0;
	WavePointAccumulators.Reset();
}

void UASZoneSpawnSubsystem::HandleNightEnded()
{
	// 두 타이머가 같은 프레임에 만료되면 밤 종료 전에 남은 몫을 처리한다.
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	if (WaveDeadlineWorldTime >= 0.0 && GetWorld()->GetTimeSeconds() >= WaveDeadlineWorldTime
		&& GameState && GameState->HasPhaseTimeLimit() && GameState->GetPhaseRemainingTime() == 0.0f)
	{
		FlushWave(true);
	}
	StopWave();
	GetWorld()->GetTimerManager().ClearTimer(CampWakeTimer);
	CampWakeDeadlineWorldTime = -1.0;
	SettleCampDeaths();
	bCampMarkersDirty = true;
}

bool UASZoneSpawnSubsystem::IsNightSpawnFinished() const
{
	return !IsActive() || (WaveRoundsRemaining == 0 && WavePendingRounds == 0
		&& ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining + 0.5) == 0);
}

void UASZoneSpawnSubsystem::SpawnWaveTick()
{
	if (!IsActive() || !IsNight() || WaveUnits.IsEmpty())
	{
		StopWave();
		return;
	}
	if (GetWorld()->GetTimeSeconds() >= WaveDeadlineWorldTime)
	{
		FlushWave(false);
		return;
	}

	// 예정 회차가 끝난 뒤의 재시도는 새 몫을 더하지 않는다.
	if (WaveRoundsRemaining > 0)
	{
		--WaveRoundsRemaining;
		++WavePendingRounds;
	}
	TArray<FCandidate> Candidates = CollectWaveCandidates(GetLivingPlayerLocations());
	if (Candidates.IsEmpty())
	{
		return;
	}
	Shuffle(Candidates, Random);
	TArray<FCandidate> QuotaCandidates;
	const TArray<int32> DueCounts = ComputeWaveQuotas(Candidates, QuotaCandidates, false);
	const int32 Spawned = SpawnWaveQuotas(QuotaCandidates, DueCounts);
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(Spawned);
	}
	FinishWaveTick();
}

void UASZoneSpawnSubsystem::FlushWave(bool bNightEnding)
{
	if (WaveDeadlineWorldTime < 0.0 || !IsNight())
	{
		return;
	}
	WavePendingRounds += WaveRoundsRemaining;
	int32 Spawned = 0;
	TArray<FASMonsterSpawnGroupUnitEntry> DeferredUnits;
	const auto Release = [this, &Spawned, &DeferredUnits](TConstArrayView<FCandidate> Candidates)
	{
		TArray<FCandidate> QuotaCandidates;
		const TArray<int32> DueCounts = ComputeWaveQuotas(Candidates, QuotaCandidates, true);
		Spawned += SpawnWaveQuotas(QuotaCandidates, DueCounts, &DeferredUnits);
	};
	const TArray<FVector> Players = GetLivingPlayerLocations();
	TArray<FCandidate> Candidates = CollectWaveCandidates(Players);
	Shuffle(Candidates, Random);
	Release(Candidates);

	const auto HasOwedUnits = [this]()
	{
		return WavePendingRounds > 0 || ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining + 0.5) > 0;
	};
	const int32 NormalSpawned = Spawned;
	if (HasOwedUnits())
	{
		// 원 안에서 배치하지 못한 물량은 가까운 원 밖 지점부터 시도한다.
		const TArray<FCandidate> FallbackCandidates = CollectFallbackWaveCandidates(Players);
		for (int32 First = 0; First < FallbackCandidates.Num() && HasOwedUnits(); First += FallbackWaveBatchSize)
		{
			const int32 Count = FMath::Min(FallbackWaveBatchSize, FallbackCandidates.Num() - First);
			Release(MakeArrayView(FallbackCandidates).Slice(First, Count));
		}
	}
	if (WavePendingRounds > 0)
	{
		// 적용할 지점이 없으면 남은 회차의 기본 수량을 경고에 포함한다.
		WaveQuotaRemaining += ASSpawnRules::GetNightPointQuota(WaveUnits.Num(),
			SpawnDefinition->GetNightPlayerMultiplier(WavePlayerCount), 1, WaveReleaseCount, 1.0f) * WavePendingRounds;
	}
	const int32 Dropped = ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining + 0.5);
	if (Dropped > 0)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Night wave deadline could not place %d wave entries."), Dropped);
	}
	const TCHAR* Placement = TEXT("normal");
	if (Spawned > NormalSpawned)
	{
		Placement = NormalSpawned > 0 ? TEXT("normal + fallback") : TEXT("fallback");
	}
	else if (Spawned == 0 && Dropped > 0)
	{
		Placement = TEXT("unplaced");
	}
	UE_LOG(LogApocalypseSurvival, Log, TEXT("[ZoneSpawn] Night wave deadline flush released %d unit(s) (%s)."), Spawned, Placement);
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(Spawned);
	}
	FinishWave(bNightEnding);
}

void UASZoneSpawnSubsystem::FinishWaveTick()
{
	if (IsNightSpawnFinished())
	{
		FinishWave(false);
	}
	else if (WaveRoundsRemaining == 0 && WavePendingRounds == 0 && ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining) == 0)
	{
		// 반올림할 소수 몫은 마감 때만 내보낸다.
		GetWorld()->GetTimerManager().ClearTimer(WaveSpawnTimer);
	}
}

void UASZoneSpawnSubsystem::FinishWave(bool bNightEnding)
{
	StopWave();
	if (bNightEnding)
	{
		return;
	}
	// 마지막 배치 전에 처치가 끝났을 수도 있다.
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->TryEndNightEarly();
	}
}

TArray<UASZoneSpawnSubsystem::FCandidate> UASZoneSpawnSubsystem::CollectWaveCandidates(TConstArrayView<FVector> Players) const
{
	TArray<FCandidate> Candidates;
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld || Players.IsEmpty())
	{
		return Candidates;
	}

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
	return Candidates;
}

TArray<UASZoneSpawnSubsystem::FCandidate> UASZoneSpawnSubsystem::CollectFallbackWaveCandidates(TConstArrayView<FVector> Players) const
{
	TArray<FCandidate> Candidates;
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld || Players.IsEmpty())
	{
		return Candidates;
	}

	const double RadiusSquared = FMath::Square(SpawnDefinition->NightCircleRadius);
	for (AASMapZone* Zone : MapWorld->GetZones())
	{
		int32 Danger;
		if (!GetZoneDanger(Zone->GetZoneId(), Danger))
		{
			continue;
		}
		const TArray<FTransform> Points = Zone->GetSpawnTransforms();
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector Location = Points[Index].GetLocation();
			double DistanceSquared = TNumericLimits<double>::Max();
			for (const FVector& Player : Players)
			{
				DistanceSquared = FMath::Min(DistanceSquared, FVector::DistSquared2D(Location, Player));
			}
			if (DistanceSquared > RadiusSquared && !IsSeen(Location))
			{
				Candidates.Add({ Zone, Index, Points[Index], 0, DistanceSquared });
			}
		}
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B)
	{
		return A.DistanceSquared < B.DistanceSquared;
	});
	return Candidates;
}

TArray<int32> UASZoneSpawnSubsystem::ComputeWaveQuotas(TConstArrayView<FCandidate> Candidates,
	TArray<FCandidate>& QuotaCandidates, bool bFlush)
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
		const float OverlapWeight = Candidate.Coverage > 0 ? SpawnDefinition->GetNightOverlapWeight(Candidate.Coverage) : 1.0f;
		const double Quota = ASSpawnRules::GetNightPointQuota(WaveUnits.Num(), SpawnDefinition->GetNightPlayerMultiplier(WavePlayerCount), Candidates.Num(),
			WaveReleaseCount, MapDefinition->GetNightSpawnMultiplier(Danger), OverlapWeight) * WavePendingRounds;
		Accumulator += Quota;
		WaveQuotaRemaining += Quota;
		QuotaCandidates.Add(Candidate);
		Accumulators.Add(Accumulator);
	}
	if (!QuotaCandidates.IsEmpty())
	{
		WavePendingRounds = 0;
	}
	return ASSpawnRules::AllocateWholeUnits(Accumulators, ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining + (bFlush ? 0.5 : 0.0)));
}

int32 UASZoneSpawnSubsystem::SpawnWaveQuotas(TConstArrayView<FCandidate> Candidates, TConstArrayView<int32> DueCounts,
	TArray<FASMonsterSpawnGroupUnitEntry>* DeferredUnits)
{
	int32 SpawnedEntities = 0;
	TArray<TPair<int32, TArray<FVector>>> SpareLocations;
	int32 UnplacedEntries = 0;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		TArray<FVector> UsedLocations;
		const int32 Placed = SpawnWaveUnitsAtPoint(Candidates[Index], DueCounts[Index], UsedLocations,
			SpawnedEntities, DeferredUnits);
		UnplacedEntries += DueCounts[Index] - Placed;
		if (DeferredUnits && Placed == DueCounts[Index])
		{
			SpareLocations.Emplace(Index, MoveTemp(UsedLocations));
		}
	}
	// 마감 때 배치에 실패한 몫은 여유가 있는 지점에서 다시 시도한다.
	for (auto& Pair : SpareLocations)
	{
		if (UnplacedEntries == 0)
		{
			break;
		}
		const int32 Placed = SpawnWaveUnitsAtPoint(Candidates[Pair.Key], UnplacedEntries, Pair.Value,
			SpawnedEntities, DeferredUnits);
		UnplacedEntries -= Placed;
	}
	return SpawnedEntities;
}

int32 UASZoneSpawnSubsystem::SpawnWaveUnitsAtPoint(const FCandidate& Candidate, int32 Due, TArray<FVector>& UsedLocations,
	int32& OutSpawnedEntities, TArray<FASMonsterSpawnGroupUnitEntry>* DeferredUnits)
{
	double& Accumulator = WavePointAccumulators.FindChecked(Candidate.Zone).FindChecked(Candidate.PointIndex);
	const int32 AttemptCount = DeferredUnits ? ASSpawnRules::WholeUnitsDue(WaveQuotaRemaining + 0.5) : Due;
	int32 DeferredIndex = 0;
	int32 Placed = 0;
	const auto CommitPack = [this, &Accumulator, &Placed, &OutSpawnedEntities](FSpawnPack& Pack, int32 Entries)
	{
		Accumulator -= Entries;
		WaveQuotaRemaining -= Entries;
		Placed += Entries;
		OutSpawnedEntities += Pack.Members.Num();
		WavePack.Members.Append(MoveTemp(Pack.Members));
	};
	// 무리 크기가 1인 Mass 항목만 묶는다. 무리 항목은 SpawnUnits가 무리 단위로 한 번에 생성한다.
	const auto IsSingleMassEntry = [](const FASMonsterSpawnGroupUnitEntry& Entry)
	{
		return Entry.SpawnBackend == EASMonsterSpawnBackend::Mass && Entry.Count == 1
			&& Entry.NightPackMinCount <= 1 && Entry.NightPackMaxCount <= 1;
	};
	for (int32 Attempt = 0; Attempt < AttemptCount && Placed < Due; ++Attempt)
	{
		const bool bRetry = DeferredUnits && DeferredIndex < DeferredUnits->Num();
		if (!bRetry && WaveUnitIndex == WaveUnits.Num())
		{
			Shuffle(WaveUnits, Random);
			WaveUnitIndex = 0;
		}
		const FASMonsterSpawnGroupUnitEntry& Unit = bRetry ? (*DeferredUnits)[DeferredIndex] : WaveUnits[WaveUnitIndex];
		// 마감 배치는 실패한 유닛을 다른 지점으로 넘기므로 기존 개별 경로로 처리한다.
		if (!DeferredUnits && IsSingleMassEntry(Unit))
		{
			const int32 Limit = FMath::Min3(Due - Placed, WaveUnits.Num() - WaveUnitIndex, MaxWaveMassBatchSize);
			int32 BatchCount = 1;
			for (; BatchCount < Limit; ++BatchCount)
			{
				const FASMonsterSpawnGroupUnitEntry& Next = WaveUnits[WaveUnitIndex + BatchCount];
				if (!IsSingleMassEntry(Next) || Next.MassEntityConfig != Unit.MassEntityConfig)
				{
					break;
				}
			}
			FSpawnPack Batch;
			if (BatchCount > 1 && TrySpawnWaveMassBatch(Unit, BatchCount, Candidate, UsedLocations, Batch))
			{
				const int32 BatchPlaced = Batch.Members.Num();
				WaveUnitIndex += BatchPlaced;
				CommitPack(Batch, BatchPlaced);
				if (BatchPlaced < BatchCount)
				{
					// 이 지점에서 산개 위치를 더 못 찾았다. 남은 몫은 기존처럼 다음 회차로 넘긴다.
					break;
				}
				Attempt += BatchPlaced - 1;
				continue;
			}
		}
		const int32 PreviousLocationCount = UsedLocations.Num();
		FSpawnPack Pack = SpawnUnits(MakeArrayView(&Unit, 1),
			Candidate.Transform, Candidate.Zone->GetSpawnSettings(), EPackRole::Wave, &UsedLocations);
		if (Pack.Members.IsEmpty())
		{
			if (!DeferredUnits)
			{
				break;
			}
			// 마감 때 실패한 유닛은 다음 지점으로 넘기고 자리를 비운다.
			UsedLocations.SetNum(PreviousLocationCount, EAllowShrinking::No);
			if (!bRetry)
			{
				DeferredUnits->Add(Unit);
				++WaveUnitIndex;
			}
			++DeferredIndex;
			continue;
		}
		if (bRetry)
		{
			DeferredUnits->RemoveAt(DeferredIndex, 1, EAllowShrinking::No);
		}
		else
		{
			++WaveUnitIndex;
		}
		CommitPack(Pack, 1);
	}
	return Placed;
}

bool UASZoneSpawnSubsystem::TrySpawnWaveMassBatch(const FASMonsterSpawnGroupUnitEntry& Unit, int32 Count,
	const FCandidate& Candidate, TArray<FVector>& UsedLocations, FSpawnPack& Pack)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASZoneSpawn_BatchWaveMass);
	UWorld* World = GetWorld();
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	UMassEntityConfigAsset* Config = Unit.MassEntityConfig.Get();
	if (!NavSys || !Config || !World->GetSubsystem<UASMassMonsterSubsystem>())
	{
		return false;
	}

	const FRandomStream PreviousRandom = Random;
	const int32 PreviousLocationCount = UsedLocations.Num();
	const FASZoneSpawnSettings& Settings = Candidate.Zone->GetSpawnSettings();
	TArray<FTransform, TInlineAllocator<16>> Transforms;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FVector Location;
		if (!FindScatterLocation(Candidate.Transform, Settings, EPackRole::Wave, UsedLocations, NavSys, Location))
		{
			break;
		}
		UsedLocations.Add(Location);
		Transforms.Emplace(Candidate.Transform.GetRotation(), Location);
	}
	if (Transforms.IsEmpty())
	{
		return true;
	}

	SpawnMassUnits(*Config, Transforms, Settings, EPackRole::Wave, Pack);
	if (Pack.Members.IsEmpty())
	{
		// 실패한 생성 요청에는 엔티티가 없다. 기존 단일 유닛 경로에 같은 산개 입력을 돌려준다.
		Random = PreviousRandom;
		UsedLocations.SetNum(PreviousLocationCount, EAllowShrinking::No);
		return false;
	}
	return true;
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
	GetWorld()->GetTimerManager().ClearTimer(CampWakeTimer);
	CampWakeDeadlineWorldTime = -1.0;
	PendingCampMaterializations.Reset();
	NextCampObserverCheckAt = -1.0;
	for (FCamp& Camp : Camps)
	{
		Camp.SpawnAt = -1.0;
		if (Camp.State == ECampState::Awakened)
		{
			Camp.State = ECampState::Ready;
		}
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
	UpdateCampPresence();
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
		const bool bRespawnScheduled = Camp.SpawnAt >= 0.0
			&& (Camp.State == ECampState::RespawnPending || Camp.State == ECampState::Defeated);
		if (!Zone || (bRespawnScheduled && Camp.bNoSelectableRow))
		{
			continue;
		}
		FASCampMarkerState& Marker = Markers.AddDefaulted_GetRef();
		Marker.ZoneId = Zone->GetZoneId();
		Marker.CampId = Camp.CampId;
		Marker.Location = Camp.Anchor.GetLocation();
		Marker.bAwakened = Camp.State == ECampState::Awakened;
		if (bRespawnScheduled)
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
	TArray<FResolvedUnit, TInlineAllocator<1>> ResolvedUnits;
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
		int32 SpawnCount = Unit.Count;
		int32 MinSpawnCount = 1;
		if (Role == EPackRole::Wave && bMass)
		{
			MinSpawnCount = FMath::Max(1, Unit.NightPackMinCount);
			const int32 MaxSpawnCount = FMath::Max(MinSpawnCount, Unit.NightPackMaxCount);
			SpawnCount = MinSpawnCount < MaxSpawnCount ? Random.RandRange(MinSpawnCount, MaxSpawnCount) : MinSpawnCount;
		}
		const int32 PreviousLocationCount = UsedLocations.Num();
		const int32 PreviousMemberCount = Pack.Members.Num();
		TArray<FTransform> MassTransforms;
		for (int32 Index = 0; Index < SpawnCount; ++Index)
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
		if (MassTransforms.Num() >= MinSpawnCount)
		{
			SpawnMassUnits(*Config, MassTransforms, Settings, Role, Pack);
		}
		if (MinSpawnCount > 1 && Pack.Members.Num() == PreviousMemberCount)
		{
			// 배치 위치 또는 Entity 생성이 실패하면 이 무리가 예약한 위치를 반환한다.
			UsedLocations.SetNum(PreviousLocationCount, EAllowShrinking::No);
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
		Monster->TrackCampInteraction();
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
	// 체력이 0인 액터는 다음 틱에 사망 처리를 마친다.
	const auto IsActorDeathPending = [](const FPackMember& Member)
	{
		const AASMonsterCharacter* Monster = Member.Entity.IsSet() ? nullptr : Member.Actor.Get();
		const UAbilitySystemComponent* ASC = Monster ? Monster->GetAbilitySystemComponent() : nullptr;
		const UASHealthAttributeSet* Health = ASC ? ASC->GetSet<UASHealthAttributeSet>() : nullptr;
		return Health && Health->GetHealth() <= 0.0f && !Monster->IsDead();
	};

	const double Now = GetWorld()->GetTimeSeconds();
	TArray<FPackMember> MembersToRemove;
	for (FCamp& Camp : Camps)
	{
		if (Camp.State == ECampState::Awakened || (Camp.State == ECampState::Defeated && Camp.bChasedAtNight))
		{
			TArray<FPackMember> PendingDeaths;
			for (FPackMember& Member : Camp.Pack.Members)
			{
				if (IsActorDeathPending(Member))
				{
					PendingDeaths.Add(MoveTemp(Member));
				}
				else if (!Member.bDeathHandled && IsMemberAlive(Member))
				{
					Member.bFromCamp = true;
					WavePack.Members.Add(MoveTemp(Member));
				}
			}
			Camp.Pack.Members = MoveTemp(PendingDeaths);
			Camp.State = ECampState::RespawnPending;
			Camp.Presence = ECampPresence::Virtual;
			Camp.SelectedRowIndex = INDEX_NONE;
			Camp.UnobservedSince = -1.0;
			Camp.SpawnAt = Now + SpawnDefinition->AwakenedCampRespawnSeconds;
		}
		else if (Camp.State == ECampState::Ready
			&& (Camp.Presence == ECampPresence::Virtual
				|| Camp.Pack.Members.ContainsByPredicate([this, &IsActorDeathPending](const FPackMember& Member)
				{
					return IsMemberAlive(Member) && !IsActorDeathPending(Member);
				})))
		{
			Camp.Pack.Members.RemoveAll([&MembersToRemove, &IsActorDeathPending](const FPackMember& Member)
			{
				if (IsActorDeathPending(Member))
				{
					return false;
				}
				MembersToRemove.Add(Member);
				return true;
			});
			Camp.State = ECampState::RespawnPending;
			Camp.Presence = ECampPresence::Virtual;
			Camp.SelectedRowIndex = INDEX_NONE;
			Camp.UnobservedSince = -1.0;
			Camp.bChasedAtNight = false;
			Camp.SpawnAt = Now;
		}
	}

	// 캠프에서 분리한 뒤 제거해야 전멸로 정산되지 않는다.
	DestroyCampMembers(MembersToRemove);
}

void UASZoneSpawnSubsystem::DestroyCampMembers(TConstArrayView<FPackMember> Members)
{
	TArray<FMassEntityHandle> Handles;
	for (const FPackMember& Member : Members)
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
		TArray<int32> Candidates;
		TArray<float> Weights;
		for (int32 RowIndex = 0; RowIndex < Camp.Rows.Num(); ++RowIndex)
		{
			const FASZoneCampRow& Row = Camp.Rows[RowIndex];
			if (ASSpawnRules::IsDangerInRange(Danger, Row.MinDanger, Row.MaxDanger))
			{
				Candidates.Add(RowIndex);
				Weights.Add(Row.Weight);
			}
		}
		const int32 Selected = ASSpawnRules::PickWeightedIndex(Weights, Random);
		if (Selected == INDEX_NONE)
		{
			if (!Camp.bNoSelectableRow)
			{
				Camp.bNoSelectableRow = true;
				bCampMarkersDirty = true;
			}
			if (!Camp.bDataWarningLogged)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Zone '%s': CampId %d has no positive-weight row for danger %d."),
					*Zone->GetZoneId().ToString(), Camp.CampId, Danger);
				Camp.bDataWarningLogged = true;
			}
			continue;
		}
		Camp.bNoSelectableRow = false;
		Camp.SelectedRowIndex = Candidates[Selected];
		Camp.RespawnSeconds = Camp.Rows[Camp.SelectedRowIndex].RespawnSeconds;
		Camp.State = ECampState::Ready;
		Camp.Presence = ECampPresence::Virtual;
		Camp.Pack.Members.Reset();
		Camp.UnobservedSince = -1.0;
		Camp.bChasedAtNight = false;
		Camp.SpawnAt = -1.0;
		NextCampObserverCheckAt = -1.0;
		bCampMarkersDirty = true;
	}
}

TMap<FName, float> UASZoneSpawnSubsystem::ConsumeCampClearRatios()
{
	// 위험도 단계 전환이 이 서브시스템의 틱보다 먼저 와도 같은 프레임의 전멸을 이번 추첨에 넣는다.
	// 단계 시작 처리와 같게 정산하지 않은 사망은 낮에 일어난 것으로 본다.
	SettleCampDeathsInternal(false);

	struct FCampClearCount
	{
		int32 Total = 0;
		int32 Wiped = 0;
	};
	TMap<FName, FCampClearCount> CampCounts;
	for (FCamp& Camp : Camps)
	{
		// 행이 준비된 가상 캠프도 구역을 지키고 있는 캠프와 같이 센다.
		const bool bCounted = Camp.bWipedSinceDraw || (!Camp.bChasedAtNight && Camp.State == ECampState::Ready);
		if (const AASMapZone* Zone = Camp.Zone.Get(); bCounted && Zone)
		{
			FCampClearCount& Count = CampCounts.FindOrAdd(Zone->GetZoneId());
			++Count.Total;
			Count.Wiped += Camp.bWipedSinceDraw ? 1 : 0;
		}
		Camp.bWipedSinceDraw = false;
	}

	TMap<FName, float> ClearRatios;
	for (const TPair<FName, FCampClearCount>& Pair : CampCounts)
	{
		ClearRatios.Add(Pair.Key, static_cast<float>(Pair.Value.Wiped) / Pair.Value.Total);
	}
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
		if (Camp.Presence == ECampPresence::Materialized && bRunning)
		{
			const bool bHasSurvivors = HasLivingMembers(Camp.Pack);
			if (bHasSurvivors && Camp.State == ECampState::Defeated)
			{
				// 부활은 기존 예약과 전멸 집계를 유지하되, 생존 중 재등장 표시를 숨긴다.
				Camp.State = Camp.bChasedAtNight ? ECampState::Awakened : ECampState::Ready;
				bCampMarkersDirty = true;
			}
			else if (!bHasSurvivors && (Camp.State == ECampState::Ready || Camp.State == ECampState::Awakened))
			{
				const bool bAwakened = Camp.State == ECampState::Awakened;
				Camp.State = ECampState::Defeated;
				bCampMarkersDirty = true;
				if (Camp.SpawnAt < 0.0)
				{
					const double Now = GetWorld()->GetTimeSeconds();
					Camp.SpawnAt = Now + Camp.RespawnSeconds;
					// 밤에 전멸한 기상 캠프는 낮 시작 후 재등장한다.
					const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
					if (bNight && bAwakened && GameState)
					{
						Camp.SpawnAt = Now + GameState->GetPhaseRemainingTime() + SpawnDefinition->AwakenedCampRespawnSeconds;
					}
					if (!bNight && !Camp.bChasedAtNight && Camp.Zone.IsValid())
					{
						Camp.bWipedSinceDraw = true;
					}
				}
			}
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
					ReportCampWaveSpawned(*GameMode, 1);
				}
			}
		}
	}
}
