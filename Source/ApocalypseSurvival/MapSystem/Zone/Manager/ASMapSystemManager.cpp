#include "MapSystem/Zone/Manager/ASMapSystemManager.h"

#include "ApocalypseSurvival.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/Core/ASMapDefinition.h"
#include "MapSystem/Zone/Core/ASMapLevelValidation.h"
#include "MapSystem/Zone/Core/ASMapStateComponent.h"
#include "MapSystem/Zone/Core/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"

AASMapSystemManager::AASMapSystemManager()
{
	PrimaryActorTick.bCanEverTick = false;
	SetReplicates(false);
	bNetLoadOnClient = false;
	SetCanBeDamaged(false);

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

bool AASMapSystemManager::InitializeMap(UASMapDefinition* InMapDefinition, UASMapStateComponent* InMapState)
{
	if (!HasAuthority())
	{
		return false;
	}

	StopMap();
	ValidationErrors.Reset();

	MapDefinition = InMapDefinition;
	MapState = InMapState;

	if (!MapDefinition)
	{
		ValidationErrors.Add(TEXT("InitializeMap: MapDefinition is null."));
	}

	if (!MapState.IsValid())
	{
		ValidationErrors.Add(TEXT("InitializeMap: MapState is null (does the GameState have UASMapStateComponent?)."));
	}

	TArray<FASZoneConfig> ZoneConfigs;
	if (MapDefinition)
	{
		if (MapDefinition->ValidateDefinition(ValidationErrors) && MapState.IsValid())
		{
			// 정의는 맵/안개 영역을 공유하는 표시 데이터이므로 구역 검증 실패 시에도 공개한다. 준비 여부는 아래 스냅샷으로 결정한다.
			MapState->ServerSetMapDefinition(MapDefinition);
		}
		CollectLevelZones();
		BuildZoneConfigs(ZoneConfigs);
		ValidateLevel(ValidationErrors);
		LogZoneOverlaps();
	}

	if (ValidationErrors.Num() > 0)
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Map initialization failed with %d error(s); OnMapReady was not sent."), ValidationErrors.Num());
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

	UE_LOG(LogApocalypseSurvival, Log, TEXT("Map ready: %d zones from %s."), ZoneConfigs.Num(), *MapDefinition->GetName());
	OnMapReady.Broadcast(this);
	return true;
}

bool AASMapSystemManager::StartMap(int32 InMatchSeed)
{
	if (!HasAuthority() || !IsMapReady())
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("StartMap called before the map was ready."));
		return false;
	}

	MatchSeed = InMatchSeed;

	const UASMapStateComponent* State = MapState.Get();
	FASMapStateSnapshot Snapshot = State->GetSnapshot();
	Snapshot.MatchId += 1;
	RuleEngine.ResetMatch(MatchSeed, Snapshot);
	Snapshot.bMapRunning = true;
	WriteSnapshot(Snapshot);

	UE_LOG(LogApocalypseSurvival, Log, TEXT("Map started. MatchSeed=%d MatchId=%d"), MatchSeed, Snapshot.MatchId);
	return true;
}

void AASMapSystemManager::HandlePhaseChanged(const FASMapPhaseContext& PhaseContext)
{
	if (!HasAuthority() || !IsMapRunning())
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("HandlePhaseChanged ignored: map is not running."));
		return;
	}

	const FASZoneDangerScheduleRow* Rule = MapDefinition->FindDangerScheduleRow(PhaseContext.Day);
	if (!Rule)
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("No danger schedule row for day %d; phase was not processed."), PhaseContext.Day);
		return;
	}

	FASMapStateSnapshot Working = MapState->GetSnapshot();
	if (RuleEngine.BeginStep(Working, PhaseContext, *Rule, BuildZonesWithPlayers()))
	{
		WriteSnapshot(Working);
	}
}

void AASMapSystemManager::StopMap()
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

TSet<FName> AASMapSystemManager::BuildZonesWithPlayers() const
{
	TSet<FName> ZonesWithPlayers;
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World)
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

FName AASMapSystemManager::FindZoneAtLocation(const FVector& Location) const
{
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	return Subsystem ? Subsystem->FindZoneIdAtLocation(Location) : NAME_None;
}

void AASMapSystemManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopMap();
	Super::EndPlay(EndPlayReason);
}

bool AASMapSystemManager::IsMapReady() const
{
	// 준비/실행 여부는 복제되는 스냅샷에만 보관한다.
	const UASMapStateComponent* State = MapState.Get();
	return State && State->GetSnapshot().bMapReady;
}

bool AASMapSystemManager::IsMapRunning() const
{
	const UASMapStateComponent* State = MapState.Get();
	return State && State->GetSnapshot().bMapRunning;
}

void AASMapSystemManager::WriteSnapshot(const FASMapStateSnapshot& WorkingState)
{
	// MapState 스냅샷만 저장된 사본이다. 변경 여부는 MapState가 판단한다.
	if (UASMapStateComponent* State = MapState.Get())
	{
		State->ServerWriteSnapshot(WorkingState);
	}
}

void AASMapSystemManager::CollectLevelZones() const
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

void AASMapSystemManager::BuildZoneConfigs(TArray<FASZoneConfig>& OutConfigs) const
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

bool AASMapSystemManager::ValidateLevel(TArray<FString>& OutErrors) const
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

void AASMapSystemManager::LogZoneOverlaps() const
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

void AASMapSystemManager::DumpState() const
{
	const UASMapStateComponent* State = MapState.Get();
	if (!State)
	{
		UE_LOG(LogApocalypseSurvival, Log, TEXT("Map: no state."));
		return;
	}

	const FASMapStateSnapshot& Snapshot = State->GetSnapshot();
	UE_LOG(LogApocalypseSurvival, Log, TEXT("=== Map state: ready=%d running=%d seed=%d match=%d phase=%s ==="),
		Snapshot.bMapReady ? 1 : 0, Snapshot.bMapRunning ? 1 : 0, MatchSeed, Snapshot.MatchId,
		*Snapshot.CurrentPhase.GetPhaseKey().ToString());

	const TSet<FName> ZonesWithPlayers = BuildZonesWithPlayers();
	for (const FASZoneRuntimeState& Zone : Snapshot.Zones)
	{
		UE_LOG(LogApocalypseSurvival, Log, TEXT("  %-12s danger=%d hasPlayers=%d"),
			*Zone.ZoneId.ToString(), Zone.DangerLevel, ZonesWithPlayers.Contains(Zone.ZoneId) ? 1 : 0);
	}
}
