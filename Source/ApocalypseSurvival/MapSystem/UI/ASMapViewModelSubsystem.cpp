#include "MapSystem/UI/ASMapViewModelSubsystem.h"

#include "Core/Framework/ASGameState.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "MassCommonFragments.h"
#include "MassEntityQuery.h"
#include "MassEntitySubsystem.h"
#include "MassExecutionContext.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Quests/ASQuestComponent.h"
#include "MVVMGameSubsystem.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MapSystem/UI/ASMapViewModel.h"
#include "MapSystem/UI/ASRadiationGaugeViewModel.h"
#include "MapSystem/UI/ASZoneHudViewModel.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogASMapViewModelSubsystem, Log, All);

namespace ASMapViewModelSubsystemPrivate
{
	constexpr double ZoneHudHoldSeconds = 1.0;
	constexpr double MarkerRefreshInterval = 0.1;
	constexpr double JammedAllyRefreshSeconds = 5.0;

	void RefreshMassEnemyMarkerLocations(UWorld* World, TArray<FVector>& Locations)
	{
		UMassEntitySubsystem* Subsystem = World ? World->GetSubsystem<UMassEntitySubsystem>() : nullptr;
		if (!Subsystem)
		{
			Locations.Reset();
			return;
		}

		FMassEntityManager& EntityManager = Subsystem->GetMutableEntityManager();
		if (EntityManager.IsProcessing())
		{
			return;
		}

		Locations.Reset();
		FMassEntityQuery Query(EntityManager.AsShared());
		Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
		FMassExecutionContext Context(EntityManager, 0.0f, false);
		Query.ForEachEntityChunk(Context, [&Locations](FMassExecutionContext& ChunkContext)
		{
			const TConstArrayView<FTransformFragment> Transforms = ChunkContext.GetFragmentView<FTransformFragment>();
			const TConstArrayView<FASMassMonsterHealthFragment> Healths = ChunkContext.GetFragmentView<FASMassMonsterHealthFragment>();
			const TConstArrayView<FASMassMonsterFogVisibilityFragment> FogStates = ChunkContext.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
			for (FMassExecutionContext::FEntityIterator EntityIt = ChunkContext.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				if (Healths[EntityIt].CurrentHealth > 0.0f && FogStates[EntityIt].bInitialized && FogStates[EntityIt].bVisibleToLocalTeam)
				{
					Locations.Add(Transforms[EntityIt].GetTransform().GetLocation());
				}
			}
		});
	}

	UMVVMViewModelCollectionObject* GetCollection(const UWorld* World)
	{
		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const UMVVMGameSubsystem* MVVMSubsystem = GameInstance ? GameInstance->GetSubsystem<UMVVMGameSubsystem>() : nullptr;
		return MVVMSubsystem ? MVVMSubsystem->GetViewModelCollection() : nullptr;
	}

	FMVVMViewModelContext MakeContext(const UObject* ViewModel, FName Name)
	{
		FMVVMViewModelContext Context;
		Context.ContextClass = ViewModel->GetClass();
		Context.ContextName = Name;
		return Context;
	}
}

UASMapViewModelSubsystem* UASMapViewModelSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UASMapViewModelSubsystem>() : nullptr;
}

void UASMapViewModelSubsystem::SetShowNightSpawnRing(bool bShow)
{
	bShowNightSpawnRing = bShow;
}

void UASMapViewModelSubsystem::SetShowAllCampMarkers(bool bShow)
{
	bShowAllCampMarkers = bShow;
	LastMarkerRefreshTime = -1.0;
}

void UASMapViewModelSubsystem::SetShowAllLootChestMarkers(bool bShow)
{
	bShowAllLootChestMarkers = bShow;
	LastDiscoveryTime = -1.0;
}

const UASMapViewModelSubsystem::FMarkerData& UASMapViewModelSubsystem::GetMarkerData()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return MarkerData;
	}

	// 요청이 없으면 월드를 조회하지 않는다. 일시 정지 중에도 갱신 간격을 유지한다.
	const double Now = World->GetRealTimeSeconds();
	if (LastMarkerRefreshTime < 0.0 || Now < LastMarkerRefreshTime
		|| Now - LastMarkerRefreshTime >= ASMapViewModelSubsystemPrivate::MarkerRefreshInterval)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ASMapWidget_CollectMarkers);
		LastMarkerRefreshTime = Now;
		const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(this);
		const AASFogOfWarManager* FogManager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
		ASMapViewModelSubsystemPrivate::RefreshMassEnemyMarkerLocations(World, MarkerData.MassEnemyMarkerLocations);
		const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
		if (State)
		{
			ResetMarkerDiscoveryForMatch(State->GetSnapshot().MatchId);
		}
		RefreshCampMarkers(State, FogManager);
		const UGameInstance* Instance = World->GetGameInstance();
		const APlayerController* Player = Instance ? Instance->GetFirstLocalPlayerController(World) : nullptr;
		const UASQuestComponent* Quests = Player && Player->PlayerState
			? Player->PlayerState->FindComponentByClass<UASQuestComponent>() : nullptr;
		MarkerData.QuestMarkerLocations = Quests ? Quests->GetQuestMapMarkerLocations() : TArray<FVector>();
	}
	return MarkerData;
}

void UASMapViewModelSubsystem::DiscoverMarkers()
{
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASVisionWorldSubsystem* Vision = UASVisionWorldSubsystem::Get(this);
	const AASFogOfWarManager* FogManager = Vision ? Vision->GetFogOfWarManager() : nullptr;
	if (State)
	{
		ResetMarkerDiscoveryForMatch(State->GetSnapshot().MatchId);
	}
	RefreshLootChestMarkers(State, FogManager);
	if (!State)
	{
		return;
	}
	// 디버그 맵 공개는 모든 위치를 보이게 하므로 발견으로 남기지 않는다.
	if (!FogManager || !FogManager->HasLocalVisionMask() || FogManager->IsDebugMapRevealed())
	{
		return;
	}
	for (const FASCampMarkerState& Camp : State->GetCampMarkers())
	{
		const TPair<FName, int32> Key(Camp.ZoneId, Camp.CampId);
		if (!DiscoveredCamps.Contains(Key) && FogManager->IsLocationVisibleLocally(Camp.Location))
		{
			DiscoveredCamps.Add(Key);
		}
	}
}

void UASMapViewModelSubsystem::ResetMarkerDiscoveryForMatch(int32 MatchId)
{
	if (MatchId != DiscoveredMatchId)
	{
		DiscoveredCamps.Reset();
		DiscoveredLootChests.Reset();
		CampRespawnTotals.Reset();
		DiscoveredMatchId = MatchId;
		LastDiscoveryTime = -1.0;
		if (MapViewModel)
		{
			MapViewModel->SetLootChestMarkers({});
		}
	}
}

void UASMapViewModelSubsystem::RefreshLootChestMarkers(const UASMapStateComponent* State, const AASFogOfWarManager* FogManager)
{
	if (!MapViewModel)
	{
		return;
	}
	if (!State)
	{
		MapViewModel->SetLootChestMarkers({});
		return;
	}

	TArray<FASLootChestMapMarker> VisibleMarkers;
	const bool bHasLocalVision = FogManager && FogManager->HasLocalVisionMask();
	const bool bDebugRevealed = FogManager && FogManager->IsDebugMapRevealed();
	for (const FASLootChestMarkerState& Chest : State->GetLootChestMarkers())
	{
		const bool bDiscovered = DiscoveredLootChests.Contains(Chest.ChestId);
		const bool bVisible = !bDiscovered && bHasLocalVision && FogManager->IsLocationVisibleLocally(Chest.Location);
		if (bVisible && !bDebugRevealed)
		{
			DiscoveredLootChests.Add(Chest.ChestId);
		}
		if (bShowAllLootChestMarkers || bDiscovered || bVisible)
		{
			VisibleMarkers.Add({ Chest.Location, Chest.bOpened, Chest.Rarity });
		}
	}
	MapViewModel->SetLootChestMarkers(MoveTemp(VisibleMarkers));
}

void UASMapViewModelSubsystem::RefreshCampMarkers(const UASMapStateComponent* State, const AASFogOfWarManager* FogManager)
{
	MarkerData.CampMarkers.Reset();
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	if (!State || !GameState)
	{
		return;
	}
	const double Now = GameState->GetServerWorldTimeSeconds();
	const bool bDebugRevealed = FogManager && FogManager->IsDebugMapRevealed();
	for (const FASCampMarkerState& Camp : State->GetCampMarkers())
	{
		const TPair<FName, int32> Key(Camp.ZoneId, Camp.CampId);
		if (Camp.bAwakened)
		{
			DiscoveredCamps.Add(Key);
		}
		else if (!bShowAllCampMarkers && !bDebugRevealed && !DiscoveredCamps.Contains(Key))
		{
			continue;
		}
		FCampMarker& Marker = MarkerData.CampMarkers.AddDefaulted_GetRef();
		Marker.Location = Camp.Location;
		Marker.bAwakened = Camp.bAwakened;
		if (Camp.RespawnServerTime > 0.0f)
		{
			Marker.RespawnRemainingSeconds = static_cast<float>(FMath::Max(0.0, Camp.RespawnServerTime - Now));
			FCampRespawnTotal& Total = CampRespawnTotals.FindOrAdd(Key);
			if (!FMath::IsNearlyEqual(Total.ServerTime, Camp.RespawnServerTime, 0.01f))
			{
				Total.ServerTime = Camp.RespawnServerTime;
				Total.TotalSeconds = Marker.RespawnRemainingSeconds;
			}
			Total.TotalSeconds = FMath::Max(Total.TotalSeconds, Marker.RespawnRemainingSeconds);
			Marker.RespawnTotalSeconds = Total.TotalSeconds;
		}
		else
		{
			CampRespawnTotals.Remove(Key);
		}
	}
}

bool UASMapViewModelSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UASMapViewModelSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_DedicatedServer || !UASMapFunctionLibrary::LevelHasMapZones(&InWorld))
	{
		return;
	}

	using namespace ASMapViewModelSubsystemPrivate;

	ZoneHudViewModel = NewObject<UASZoneHudViewModel>(this);
	RadiationGaugeViewModel = NewObject<UASRadiationGaugeViewModel>(this);
	MapViewModel = NewObject<UASMapViewModel>(this);

	// 위젯 바인딩 전에 스냅샷을 읽어 늦게 참가해도 현재 상태로 시작하게 한다.
	RefreshZoneHud();
	RefreshRadiationGauge(UASMapFunctionLibrary::GetLocalViewPawn(this));

	if (UMVVMViewModelCollectionObject* Collection = GetCollection(&InWorld))
	{
		Collection->AddViewModelInstance(MakeContext(ZoneHudViewModel, UASZoneHudViewModel::GlobalName), ZoneHudViewModel);
		Collection->AddViewModelInstance(MakeContext(RadiationGaugeViewModel, UASRadiationGaugeViewModel::GlobalName),
			RadiationGaugeViewModel);
		Collection->AddViewModelInstance(MakeContext(MapViewModel, UASMapViewModel::GlobalName), MapViewModel);
	}
}

void UASMapViewModelSubsystem::Deinitialize()
{
	UnregisterViewModels();
	MarkerData = FMarkerData();
	JammedAllyGhosts.Reset();
	DiscoveredLootChests.Reset();
	CampRespawnTotals.Reset();
	LastMarkerRefreshTime = -1.0;
	Super::Deinitialize();
}

void UASMapViewModelSubsystem::UnregisterViewModels()
{
	UMVVMViewModelCollectionObject* Collection = ASMapViewModelSubsystemPrivate::GetCollection(GetWorld());
	if (!Collection)
	{
		return;
	}

	if (ZoneHudViewModel)
	{
		Collection->RemoveAllViewModelInstance(ZoneHudViewModel);
	}
	if (RadiationGaugeViewModel)
	{
		Collection->RemoveAllViewModelInstance(RadiationGaugeViewModel);
	}
	if (MapViewModel)
	{
		Collection->RemoveAllViewModelInstance(MapViewModel);
	}
}

bool UASMapViewModelSubsystem::IsTickable() const
{
	return ZoneHudViewModel != nullptr;
}

void UASMapViewModelSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	RefreshZoneHud();
	const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(this);
	// 개인 위험 표시는 관전 중이면 관전 대상을 따른다.
	const APawn* ViewPawn = UASMapFunctionLibrary::GetLocalViewPawn(this);
	RefreshRadiationGauge(ViewPawn);
	RefreshJammedAllyGhosts(Pawn);

	// 맵 위젯이 그려지지 않는 동안에도 시야에 들어온 캠프와 상자를 발견으로 남긴다.
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (LastDiscoveryTime < 0.0 || Now < LastDiscoveryTime
		|| Now - LastDiscoveryTime >= ASMapViewModelSubsystemPrivate::MarkerRefreshInterval)
	{
		LastDiscoveryTime = Now;
		DiscoverMarkers();
	}

	if (MapViewModel)
	{
		RefreshZoneEvents(ViewPawn);
		const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
		const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
		MapViewModel->SetLocalJammed(ASMapAbilityUtils::HasJammedTag(ViewPawn));
		MapViewModel->SetNightWave(GameState && GameState->GetCurrentPhase() == EGamePhase::Night,
			GameState ? GameState->GetWaveSpawnedCount() : 0,
			GameState ? GameState->GetWaveKilledCount() : 0,
			MapState ? MapState->GetNightCampSpawnedCount() : 0);

		if (MapViewModel->IsExpandedMapOpen())
		{
			const UASMapDefinition* Definition = MapState ? MapState->GetMapDefinition() : nullptr;
			MapViewModel->SetZoneEventLegend(UASMapViewModel::BuildZoneEventLegend(
				Definition ? Definition->ZoneEffectDefinition.Get() : nullptr));
			MapViewModel->SetZoneEventMapEntries(MapState && GameState
				? UASMapViewModel::BuildZoneEventMapEntries(*MapState, GameState->GetServerWorldTimeSeconds())
				: TArray<FASZoneEventMapEntry>());
			MapViewModel->SetToggleMapKeyText(ResolveToggleMapKeyText());

			const FMarkerData& Markers = GetMarkerData();
			int32 RespawningCamps = 0;
			for (const FCampMarker& Marker : Markers.CampMarkers)
			{
				if (Marker.RespawnRemainingSeconds >= 0.0f)
				{
					++RespawningCamps;
				}
			}
			MapViewModel->SetMapStatus(GameState ? GameState->GetTeamRevivesRemaining() : 0,
				Markers.CampMarkers.Num(), RespawningCamps, MapViewModel->GetLootChestMarkers().Num());
		}
		else
		{
			MapViewModel->SetZoneEventLegend({});
			MapViewModel->SetZoneEventMapEntries({});
		}
	}
}

void UASMapViewModelSubsystem::RefreshJammedAllyGhosts(const APawn* LocalPawn)
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World->GetGameState();
	if (!GameState)
	{
		JammedAllyGhosts.Reset();
		return;
	}

	const double Now = World->GetTimeSeconds();
	TArray<const APawn*, TInlineAllocator<4>> JammedPawns;
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const APawn* Pawn = IsValid(PlayerState) ? PlayerState->GetPawn() : nullptr;
		if (!IsValid(Pawn) || Pawn == LocalPawn || ASMapAbilityUtils::HasDeadTag(Pawn)
			|| !ASMapAbilityUtils::HasJammedTag(Pawn))
		{
			continue;
		}

		JammedPawns.Add(Pawn);
		FJammedAllyGhost& Ghost = JammedAllyGhosts.FindOrAdd(TWeakObjectPtr<const APawn>(Pawn));
		if (Ghost.LastRefreshTime < 0.0 || Now < Ghost.LastRefreshTime
			|| Now - Ghost.LastRefreshTime >= ASMapViewModelSubsystemPrivate::JammedAllyRefreshSeconds)
		{
			Ghost.Location = Pawn->GetActorLocation();
			Ghost.LastRefreshTime = Now;
		}
	}

	for (auto It = JammedAllyGhosts.CreateIterator(); It; ++It)
	{
		if (!JammedPawns.Contains(It.Key().Get()))
		{
			It.RemoveCurrent();
		}
	}
}

FText UASMapViewModelSubsystem::ResolveToggleMapKeyText()
{
	if (!bTriedLoadingToggleMapAction)
	{
		bTriedLoadingToggleMapAction = true;
		constexpr const TCHAR* ActionPath = TEXT("/Game/ApocalypseSurvival/Core/Input/Actions/IA_ToggleMap.IA_ToggleMap");
		ToggleMapAction = LoadObject<UInputAction>(nullptr, ActionPath, {}, LOAD_NoWarn | LOAD_Quiet);
		if (!ToggleMapAction)
		{
			UE_LOG(LogASMapViewModelSubsystem, Warning, TEXT("Failed to load map toggle input action: %s"), ActionPath);
		}
	}

	const ULocalPlayer* LocalPlayer = GetWorld()->GetFirstLocalPlayerFromController();
	const UEnhancedInputLocalPlayerSubsystem* EnhancedInput = LocalPlayer
		? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (ToggleMapAction && EnhancedInput)
	{
		// 현재 적용된 입력 매핑에서 키 재지정 결과를 읽는다.
		for (const FKey& Key : EnhancedInput->QueryKeysMappedToAction(ToggleMapAction))
		{
			if (Key.IsValid() && !Key.IsGamepadKey())
			{
				return Key.GetDisplayName();
			}
		}
	}

	return NSLOCTEXT("ASMapViewModelSubsystem", "UnboundToggleMapKey", "미지정");
}

void UASMapViewModelSubsystem::RefreshZoneHud()
{
	if (!ZoneHudViewModel)
	{
		return;
	}

	FASZoneHudInfo Info;
	if (const APawn* Pawn = UASMapFunctionLibrary::GetLocalViewPawn(this))
	{
		Info = UASMapFunctionLibrary::GetZoneHudInfoAtLocation(this, Pawn->GetActorLocation());
	}
	const double Now = GetWorld()->GetTimeSeconds();

	// 구역 경계 틈에서 HUD가 깜빡이지 않게 한다.
	if (Info.bInZone)
	{
		HeldZoneId = Info.ZoneId;
		HeldZoneEndTime = Now + ASMapViewModelSubsystemPrivate::ZoneHudHoldSeconds;
	}
	else if (!HeldZoneId.IsNone() && Now < HeldZoneEndTime)
	{
		Info = UASMapFunctionLibrary::GetZoneHudInfo(this, HeldZoneId);
	}
	else
	{
		HeldZoneId = NAME_None;
	}
	ZoneHudViewModel->SetInfo(Info);
}

void UASMapViewModelSubsystem::RefreshZoneEvents(const APawn* Pawn)
{
	const FName ZoneId = Pawn
		? UASMapFunctionLibrary::FindZoneIdAtLocation(this, Pawn->GetActorLocation()) : NAME_None;
	if (ZoneId.IsNone())
	{
		MapViewModel->SetLocalJamWarning(false);
		MapViewModel->SetZoneEvents(FText::GetEmpty(), {});
		return;
	}

	const FASZoneHudInfo Info = UASMapFunctionLibrary::GetZoneHudInfo(this, ZoneId);
	const FText Title = FText::Format(NSLOCTEXT("ASMapViewModelSubsystem", "ZoneEventTitle", "현재 구역 이벤트 · {0}"),
		Info.bInZone ? Info.DisplayName : FText::FromName(ZoneId));

	TArray<FASZoneEventPanelEntry> Entries;
	bool bLocalJamWarning = false;
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapDefinition* Definition = MapState ? MapState->GetMapDefinition() : nullptr;
	const UASZoneEffectDefinition* ZoneEffects = Definition ? Definition->ZoneEffectDefinition.Get() : nullptr;
	if (ZoneEffects)
	{
		TArray<FASZoneEventStatus> Statuses;
		if (const AGameStateBase* GameState = GetWorld()->GetGameState())
		{
			MapState->GetZoneEventStates(ZoneId, GameState->GetServerWorldTimeSeconds(), Statuses);
		}

		bLocalJamWarning = Statuses.ContainsByPredicate([ZoneEffects](const FASZoneEventStatus& Status)
		{
			const FASZoneEventSettings* Event = Status.bWarning ? ZoneEffects->FindEvent(Status.EventId) : nullptr;
			return Event && Event->bJamsSignal;
		});

		for (const FASZoneEventSettings& Event : ZoneEffects->Events)
		{
			if (!Event.ZoneIds.Contains(ZoneId))
			{
				continue;
			}
			FASZoneEventPanelEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Name = Event.DisplayName;
			Entry.Description = Event.Description;
			const FASZoneEventStatus* Status = Statuses.FindByPredicate(
				[&Event](const FASZoneEventStatus& Candidate) { return Candidate.EventId == Event.EventId; });
			if (Status && (Status->bActive || Status->bWarning))
			{
				Entry.State = Status->bActive ? EASZoneEventPanelState::Active : EASZoneEventPanelState::Warning;
				Entry.Status = FText::Format(Status->bActive
					? NSLOCTEXT("ASMapViewModelSubsystem", "ZoneEventActive", "진행 중 {0}초")
					: NSLOCTEXT("ASMapViewModelSubsystem", "ZoneEventWarning", "곧 시작 {0}초"),
					FMath::CeilToInt32(Status->SecondsLeft));
			}
			else
			{
				Entry.Status = NSLOCTEXT("ASMapViewModelSubsystem", "ZoneEventIdle", "대기");
			}
		}
	}

	MapViewModel->SetLocalJamWarning(bLocalJamWarning);
	MapViewModel->SetZoneEvents(Title, MoveTemp(Entries));
}

void UASMapViewModelSubsystem::RefreshRadiationGauge(const APawn* Pawn)
{
	if (RadiationGaugeViewModel)
	{
		float Radiation = 0.0f;
		const bool bHasRadiation = ASMapAbilityUtils::GetRadiation(Pawn, Radiation);
		RadiationGaugeViewModel->SetRadiation(bHasRadiation ? Radiation : 0.0f, ASMapAbilityUtils::HasIrradiatedTag(Pawn));
	}
}

TStatId UASMapViewModelSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASMapViewModelSubsystem, STATGROUP_Tickables);
}
