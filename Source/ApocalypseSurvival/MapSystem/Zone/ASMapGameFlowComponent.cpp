#include "MapSystem/Zone/ASMapGameFlowComponent.h"

#include "ApocalypseSurvival.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapLevelValidation.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"
#if WITH_EDITOR
#include "GameDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#endif

namespace ASMapGameFlowPrivate
{
	const TCHAR* DefaultMapDefinitionPath = TEXT("/Game/ApocalypseSurvival/Data/Map/DA_MapDefinition.DA_MapDefinition");

#if WITH_EDITOR
	// 기본 정의는 네이티브 soft 기본값이라 쿡된 맵에 저장되지 않을 수 있으므로 쿡 대상에 직접 넣는다.
	// 쿡 커맨드렛은 엔진 초기화가 끝나기 전에 돌아가므로 모듈 로드 시점에 등록한다.
	FDelayedAutoRegisterHelper RegisterMapDefinitionCook(EDelayedRegisterRunPhase::ObjectSystemReady, []
	{
		FGameDelegates::Get().GetModifyCookDelegate().AddLambda(
			[](TConstArrayView<const ITargetPlatform*>, TArray<FName>& PackagesToCook, TArray<FName>&)
			{
				PackagesToCook.AddUnique(FName(*FSoftObjectPath(DefaultMapDefinitionPath).GetLongPackageName()));
			});
	});
#endif
}

UASMapGameFlowComponent::UASMapGameFlowComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
	MapDefinition = FSoftObjectPath(ASMapGameFlowPrivate::DefaultMapDefinitionPath);
}

UASMapDefinition* UASMapGameFlowComponent::GetMapDefinition() const
{
	return bMapDefinitionInitialized ? ActiveMapDefinition.Get() : MapDefinition.LoadSynchronous();
}

void UASMapGameFlowComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !Owner->HasAuthority() || !World)
	{
		return;
	}

	if (!UASMapFunctionLibrary::LevelHasMapZones(this))
	{
		UE_LOG(LogApocalypseSurvival, Verbose, TEXT("Map system inactive: no zone actors in this level."));
		return;
	}

	GameState = World->GetGameState<AASGameState>();
	AASGameState* GS = GameState.Get();
	UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!GS || !State)
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Map flow requires AASGameState with a map state component."));
		return;
	}

	// 맵 초기화 전에 단계 변경을 구독한다.
	GS->OnPhaseChanged.AddDynamic(this, &UASMapGameFlowComponent::HandleGamePhaseChanged);

	if (!InitializeMap(GetMapDefinition(), State))
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Map flow could not initialize the map. Fix the errors above."));
	}
}

void UASMapGameFlowComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AASGameState* GS = GameState.Get())
	{
		GS->OnPhaseChanged.RemoveDynamic(this, &UASMapGameFlowComponent::HandleGamePhaseChanged);
	}
	StopMap();
	GameState.Reset();

	Super::EndPlay(EndPlayReason);
}

void UASMapGameFlowComponent::RestartMap(int32 NewSeed)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsMapReady())
	{
		return;
	}

	StopMap();
	const int32 Seed = NewSeed != 0 ? NewSeed : FMath::RandRange(1, MAX_int32 - 1);
	StartMap(Seed);
}

void UASMapGameFlowComponent::HandleGamePhaseChanged(EGamePhase NewPhase)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	switch (NewPhase)
	{
	case EGamePhase::Day:
	case EGamePhase::Night:
		if (const AASGameState* GS = GameState.Get())
		{
			FASMapPhaseContext Context;
			Context.Day = GS->GetCurrentDay();
			Context.DayPhase = NewPhase == EGamePhase::Day ? EASDayPhase::Day : EASDayPhase::Night;

			if (IsMapRunning())
			{
				HandlePhaseChanged(Context);
			}
		}
		break;
	case EGamePhase::Victory:
	case EGamePhase::Defeat:
		StopMap();
		break;
	case EGamePhase::Ready:
		break;
	}
}

void UASMapGameFlowComponent::ApplyCurrentPhase()
{
	// 시작과 재시작에 최신 단계를 사용하도록 게임 시계에서 갱신한다.
	if (const AASGameState* GS = GameState.Get())
	{
		HandleGamePhaseChanged(GS->GetCurrentPhase());
	}
}

bool UASMapGameFlowComponent::InitializeMap(UASMapDefinition* InMapDefinition, UASMapStateComponent* InMapState)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}

	StopMap();
	ValidationErrors.Reset();

	ActiveMapDefinition = InMapDefinition;
	bMapDefinitionInitialized = true;
	MapState = InMapState;

	if (!ActiveMapDefinition)
	{
		ValidationErrors.Add(TEXT("InitializeMap: MapDefinition is null."));
	}

	if (!MapState.IsValid())
	{
		ValidationErrors.Add(TEXT("InitializeMap: MapState is null (does the GameState have UASMapStateComponent?)."));
	}

	TArray<FASZoneConfig> ZoneConfigs;
	if (ActiveMapDefinition)
	{
		if (ActiveMapDefinition->ValidateDefinition(ValidationErrors) && MapState.IsValid())
		{
			// 정의는 맵/안개 영역을 공유하는 표시 데이터이므로 구역 검증 실패 시에도 공개한다. 준비 여부는 아래 스냅샷으로 결정한다.
			MapState->ServerSetMapDefinition(ActiveMapDefinition);
		}
		CollectLevelZones();
		BuildZoneConfigs(ZoneConfigs);
		ValidateLevel(ValidationErrors);
		LogZoneOverlaps();
	}

	if (ValidationErrors.Num() > 0)
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Map initialization failed with %d error(s)."), ValidationErrors.Num());
		for (const FString& Error : ValidationErrors)
		{
			UE_LOG(LogApocalypseSurvival, Error, TEXT("  %s"), *Error);
		}

		// 이전 초기화 성공의 준비 플래그를 남기지 않는다.
		if (const UASMapStateComponent* State = MapState.Get())
		{
			FASMapStateSnapshot Snapshot = State->GetSnapshot();
			Snapshot.bMapReady = false;
			Snapshot.bMapRunning = false;
			WriteSnapshot(Snapshot);
		}
		return false;
	}

	RuleEngine.Configure(ZoneConfigs);

	const UASMapStateComponent* State = MapState.Get();

	FASMapStateSnapshot Snapshot = State->GetSnapshot();
	RuleEngine.ResetMatch(0, Snapshot);
	Snapshot.bMapReady = true;
	Snapshot.bMapRunning = false;
	WriteSnapshot(Snapshot);

	UE_LOG(LogApocalypseSurvival, Log, TEXT("Map ready: %d zones from %s."), ZoneConfigs.Num(), *ActiveMapDefinition->GetName());

	// 맵이 준비되면 바로 시작한다.
	const int32 Seed = MatchSeed != 0 ? MatchSeed : FMath::RandRange(1, MAX_int32 - 1);
	StartMap(Seed);
	return true;
}

bool UASMapGameFlowComponent::StartMap(int32 InMatchSeed)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsMapReady())
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("StartMap called before the map was ready."));
		return false;
	}

	ActiveMatchSeed = InMatchSeed;

	const UASMapStateComponent* State = MapState.Get();
	FASMapStateSnapshot Snapshot = State->GetSnapshot();
	Snapshot.MatchId += 1;
	RuleEngine.ResetMatch(ActiveMatchSeed, Snapshot);
	Snapshot.bMapRunning = true;
	WriteSnapshot(Snapshot);

	UE_LOG(LogApocalypseSurvival, Log, TEXT("Map started. MatchSeed=%d MatchId=%d"), ActiveMatchSeed, Snapshot.MatchId);
	ApplyCurrentPhase();
	return true;
}

void UASMapGameFlowComponent::HandlePhaseChanged(const FASMapPhaseContext& PhaseContext)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsMapRunning())
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("HandlePhaseChanged ignored: map is not running."));
		return;
	}

	const int32 RuleDay = PhaseContext.DayPhase == EASDayPhase::Night ? PhaseContext.Day + 1 : PhaseContext.Day;
	const FASZoneDangerScheduleRow* Rule = ActiveMapDefinition->FindDangerScheduleRow(RuleDay);
	if (!Rule)
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("No danger schedule row for day %d; phase was not processed."), RuleDay);
		return;
	}

	FASMapStateSnapshot Working = MapState->GetSnapshot();
	TMap<FName, float> ZoneClearRatios;
	int32 PlayerCount = 0;
	// 실제 추첨 스텝에서만 캠프 정리 집계를 비우고 접속 인원을 확인한다.
	if (RuleEngine.WillDrawDanger(PhaseContext))
	{
		UWorld* World = GetWorld();
		UASZoneSpawnSubsystem* ZoneSpawn = World->GetSubsystem<UASZoneSpawnSubsystem>();
		if (ZoneSpawn && ZoneSpawn->IsActive())
		{
			ZoneClearRatios = ZoneSpawn->ConsumeCampClearRatios();
		}
		const AASGameState* GS = GameState.Get();
		PlayerCount = GS ? GS->PlayerArray.Num() : 0;
	}
	if (RuleEngine.BeginStep(Working, PhaseContext, *Rule, BuildZonesWithPlayers(), ZoneClearRatios,
		ActiveMapDefinition->GetDangerRisePlayerMultiplier(PlayerCount), ActiveMapDefinition->GetDangerStayPlayerMultiplier(PlayerCount)))
	{
		WriteSnapshot(Working);
	}
}

void UASMapGameFlowComponent::StopMap()
{
	if (!IsMapRunning())
	{
		return;
	}

	FASMapStateSnapshot Working = MapState->GetSnapshot();
	Working.bMapRunning = false;
	WriteSnapshot(Working);

	UE_LOG(LogApocalypseSurvival, Log, TEXT("Map stopped. Final zone state kept for results."));
}

#if !UE_BUILD_SHIPPING
bool UASMapGameFlowComponent::DebugSetZoneDanger(FName ZoneId, int32 DangerLevel)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || ZoneId.IsNone()
		|| DangerLevel < ASMap::MinDangerLevel || DangerLevel > ASMap::MaxDangerLevel)
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const AASGameState* GS = World ? World->GetGameState<AASGameState>() : nullptr;
	if (!GS || GS->GetCurrentPhase() == EGamePhase::Ready || !IsMapReady() || !IsMapRunning())
	{
		return false;
	}

	FASMapStateSnapshot Working = MapState->GetSnapshot();
	FASZoneRuntimeState* Zone = Working.Zones.FindByPredicate([ZoneId](const FASZoneRuntimeState& Candidate)
	{
		return Candidate.ZoneId == ZoneId;
	});
	if (!Zone)
	{
		return false;
	}

	Zone->DangerLevel = DangerLevel;
	Zone->bDangerRisePending = false;
	Zone->bDangerDropPending = false;
	WriteSnapshot(Working);
	return true;
}
#endif

TSet<FName> UASMapGameFlowComponent::BuildZonesWithPlayers() const
{
	TSet<FName> ZonesWithPlayers;
	UWorld* World = GetWorld();
	if (!GetOwner() || !GetOwner()->HasAuthority() || !World)
	{
		return ZonesWithPlayers;
	}

	// 호출할 때마다 새로 조사한다. 구역 밖의 플레이어는 어느 구역에도 넣지 않는다.
	TArray<const APawn*> Pawns;
	ASMapAbilityUtils::GetLivingPlayerPawns(World, Pawns);
	for (const APawn* Pawn : Pawns)
	{
		const FName ZoneId = FindZoneAtLocation(Pawn->GetActorLocation());
		if (!ZoneId.IsNone())
		{
			ZonesWithPlayers.Add(ZoneId);
		}
	}
	return ZonesWithPlayers;
}

FName UASMapGameFlowComponent::FindZoneAtLocation(const FVector& Location) const
{
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	return Subsystem ? Subsystem->FindZoneIdAtLocation(Location) : NAME_None;
}

bool UASMapGameFlowComponent::IsMapReady() const
{
	// 준비/실행 여부는 복제되는 스냅샷에만 보관한다.
	const UASMapStateComponent* State = MapState.Get();
	return State && State->GetSnapshot().bMapReady;
}

bool UASMapGameFlowComponent::IsMapRunning() const
{
	const UASMapStateComponent* State = MapState.Get();
	return State && State->GetSnapshot().bMapRunning;
}

void UASMapGameFlowComponent::WriteSnapshot(const FASMapStateSnapshot& WorkingState)
{
	// MapState 스냅샷만 저장된 사본이다. 변경 여부는 MapState가 판단한다.
	if (UASMapStateComponent* State = MapState.Get())
	{
		State->ServerWriteSnapshot(WorkingState);
	}
}

void UASMapGameFlowComponent::CollectLevelZones() const
{
	UWorld* World = GetWorld();
	UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	if (!World || !Subsystem)
	{
		return;
	}

	// 구역은 BeginPlay에서 직접 등록한다. 아직 플레이를 시작하지 않은 액터도 여기서 수집한다.
	for (TActorIterator<AASMapZone> It(World); It; ++It)
	{
		Subsystem->RegisterZone(*It);
	}
}

void UASMapGameFlowComponent::BuildZoneConfigs(TArray<FASZoneConfig>& OutConfigs) const
{
	OutConfigs.Reset();
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}

	const TArray<AASMapZone*>& Zones = Subsystem->GetZones();
	for (const AASMapZone* Zone : Zones)
	{
		FASZoneConfig& Config = OutConfigs.AddDefaulted_GetRef();
		Config.ZoneId = Zone->GetZoneId();
		Config.InitialDangerLevel = Zone->GetInitialDangerLevel();
	}
}

bool UASMapGameFlowComponent::ValidateLevel(TArray<FString>& OutErrors) const
{
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	if (!Subsystem)
	{
		OutErrors.Add(TEXT("ValidateLevel: map subsystem missing."));
		return false;
	}
	TArray<FString> Warnings;
	const bool bValid = ASMapLevelValidation::ValidateZones(Subsystem->GetZones(), OutErrors, Warnings);
	for (const FString& Warning : Warnings)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("%s"), *Warning);
	}
	return bValid;
}

void UASMapGameFlowComponent::LogZoneOverlaps() const
{
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}

	// GetZones는 ZoneId 사전순이므로 겹친 위치는 앞쪽 구역으로 결정된다.
	TArray<TPair<const AASMapZone*, const AASMapZone*>> Overlaps;
	ASMapLevelValidation::FindOverlappingZones(Subsystem->GetZones(), Overlaps);
	for (const TPair<const AASMapZone*, const AASMapZone*>& Pair : Overlaps)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Zones '%s' and '%s' overlap; locations in the overlap resolve to '%s' (ZoneId order)."),
			*Pair.Key->GetZoneId().ToString(), *Pair.Value->GetZoneId().ToString(), *Pair.Key->GetZoneId().ToString());
	}
}

void UASMapGameFlowComponent::DumpState() const
{
	const UASMapStateComponent* State = MapState.Get();
	if (!State)
	{
		UE_LOG(LogApocalypseSurvival, Log, TEXT("Map: no state."));
		return;
	}

	const FASMapStateSnapshot& Snapshot = State->GetSnapshot();
	UE_LOG(LogApocalypseSurvival, Log, TEXT("=== Map state: ready=%d running=%d seed=%d match=%d phase=%s ==="),
		Snapshot.bMapReady ? 1 : 0, Snapshot.bMapRunning ? 1 : 0, ActiveMatchSeed, Snapshot.MatchId,
		*Snapshot.CurrentPhase.GetPhaseKey().ToString());

	const TSet<FName> ZonesWithPlayers = BuildZonesWithPlayers();
	for (const FASZoneRuntimeState& Zone : Snapshot.Zones)
	{
		UE_LOG(LogApocalypseSurvival, Log, TEXT("  %-12s danger=%d hasPlayers=%d pending=%d dropPending=%d"),
			*Zone.ZoneId.ToString(), Zone.DangerLevel, ZonesWithPlayers.Contains(Zone.ZoneId) ? 1 : 0,
			Zone.bDangerRisePending ? 1 : 0, Zone.bDangerDropPending ? 1 : 0);
	}
}
