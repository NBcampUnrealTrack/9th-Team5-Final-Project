#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Loading/ASMonsterAssetPreloadSubsystem.h"
#include "Core/Loading/ASMonsterPreloadRequest.h"
#include "Core/UI/ASLoadingScreenSubsystem.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "ShaderPipelineCache.h"
#include "Core/Loading/ASLoadingDefinition.h"
#include "Core/Loading/ASLoadingLevel.h"
#include "Core/Framework/ASGameInstance.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASHubMainMenuGameMode.h"
#include "Core/Framework/ASPlayerState.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Items/Data/ASAmmoCatalog.h"
#include "UObject/Package.h"
#include "Skills/Settings/ASSkillSettingsSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Components/PrimitiveComponent.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif

void UASLoadingFlowSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UASLoadingScreenSubsystem>();
	FWorldDelegates::OnGameInstanceWorldChanged.AddUObject(this, &ThisClass::HandleWorldChanged);
	FWorldDelegates::OnSeamlessTravelStart.AddUObject(this, &ThisClass::HandleSeamlessTravelStart);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::Tick));
}

void UASLoadingFlowSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	FWorldDelegates::OnGameInstanceWorldChanged.RemoveAll(this);
	FWorldDelegates::OnSeamlessTravelStart.RemoveAll(this);
	Tasks.Empty();
	TaskOrder.Reset();
	bActive = false;
	bAwaitingMatchStart = false;
	ReleaseDestinationPreload();
	ReleaseFrontendReadAhead(TEXT("deinitialize"));
	ReleaseMonsterPreload();
	GrenadePreload.Reset();
	ReleaseAmmoImpactPreload();
	Super::Deinitialize();
}

FString UASLoadingFlowSubsystem::NormalizeMapName(const FString& MapName)
{
	FString CleanName = MapName;
	int32 OptionsIndex;
	if (CleanName.FindChar(TEXT('?'), OptionsIndex)) CleanName.LeftInline(OptionsIndex);
	FString Package = FPackageName::ObjectPathToPackageName(CleanName);
	const FString Short = FPackageName::GetShortName(Package);
	if (Short.StartsWith(TEXT("UEDPIE_")))
	{
		const int32 Separator = Short.Find(TEXT("_"), ESearchCase::CaseSensitive, ESearchDir::FromStart, 7);
		if (Separator != INDEX_NONE) Package = FPackageName::GetLongPackagePath(Package) / Short.Mid(Separator + 1);
	}
	return Package;
}

void UASLoadingFlowSubsystem::BeginLoading(FText Title, float RetryIntervalSeconds, bool bInWaitForPSO)
{
	check(IsInGameThread());
	if (!GetWorld() || !IsLoadingLevelMap(GetWorld()->GetOutermost()->GetName())) return;
	if (bActive) return;
	Tasks.Empty();
	TaskOrder.Reset();
	LoadingParty.Reset();
	LocalStage = EASLoadingMemberStage::Entering;
	LocalProgress = 0;
	CompletedTasks = 0;
	PeakPendingPSOs = 0;
	Status = {};
	Status.Phase = EASLoadingPhase::Preparing;
	Status.Title = Title.IsEmpty() ? NSLOCTEXT("ASLoading", "Title", "Loading") : Title;
	bActive = true;
	bWaitForPSO = bInWaitForPSO;
	PreloadRetryInterval = FMath::IsFinite(RetryIntervalSeconds) ? FMath::Max(1.f, RetryIntervalSeconds) : 120.f;
	StartedAt = FPlatformTime::Seconds();
	NextPreloadRetryAt = StartedAt + PreloadRetryInterval;
	ReadySince = 0;
	Publish();
}

UASLoadingDefinition* UASLoadingFlowSubsystem::GetLoadingDefinition() const
{
	const auto* Instance = Cast<UASGameInstance>(GetGameInstance());
	return Instance ? Instance->LoadingDefinition.Get() : nullptr;
}

bool UASLoadingFlowSubsystem::IsLobbyPreparationReady() const
{
	const ULocalPlayer* Player = GetGameInstance() ? GetGameInstance()->GetFirstGamePlayer() : nullptr;
	const UASSkillSettingsSubsystem* Skills = Player ? Player->GetSubsystem<UASSkillSettingsSubsystem>() : nullptr;
	return !Skills || !Skills->IsSkillPreloadRunning() || HasLobbyPreparationTimedOut(FPlatformTime::Seconds());
}

void UASLoadingFlowSubsystem::HandleSeamlessTravelStart(UWorld* World, const FString& MapName)
{
	if (!World || World->GetGameInstance() != GetGameInstance()) return;
	if (bActive || IsRunningDedicatedServer() || !IsLoadingLevelMap(MapName)) return;
	// Show the overlay as soon as the travel starts: the engine keeps the old world until outstanding async loads
	// finish. The loading level then keeps the same overlay.
	Status = {};
	Status.Phase = EASLoadingPhase::Traveling;
	Status.Title = NSLOCTEXT("ASLoading", "LevelTitle", "Preparing game");
	Publish();
}

bool UASLoadingFlowSubsystem::IsLoadingLevelMap(const FString& MapName) const
{
	const auto* Definition = GetLoadingDefinition();
	const FString Loading = Definition ? Definition->LoadingMap.ToSoftObjectPath().GetLongPackageName() : FString();
	return !Loading.IsEmpty() && NormalizeMapName(MapName) == Loading;
}

bool UASLoadingFlowSubsystem::TravelThroughLoadingLevel(const FString& DestinationMap)
{
	return StartLoadingLevelTravel(DestinationMap, false);
}

bool UASLoadingFlowSubsystem::TravelToMatchThroughLoadingLevel(const FString& DestinationMap)
{
	return StartLoadingLevelTravel(DestinationMap, true);
}

bool UASLoadingFlowSubsystem::StartLoadingLevelTravel(const FString& DestinationMap, bool bIsMatchTravel)
{
	UWorld* World = GetWorld();
	AGameModeBase* Mode = World ? World->GetAuthGameMode() : nullptr;
	const FString Target = NormalizeMapName(DestinationMap);
	const auto* Definition = GetLoadingDefinition();
	if (!Definition)
	{
		UE_LOG(LogTemp, Error, TEXT("[LoadingLevel] Assign a Loading Definition data asset in the ASGameInstance Blueprint defaults."));
		return false;
	}
	const FString Loading = Definition->LoadingMap.ToSoftObjectPath().GetLongPackageName();
	if (!FPackageName::IsValidLongPackageName(Loading) || !FPackageName::DoesPackageExist(Loading))
	{
		UE_LOG(LogTemp, Error, TEXT("[LoadingLevel] Select an existing Loading Map in the Loading Definition data asset."));
		return false;
	}
	if (!FPackageName::IsValidLongPackageName(Target) || !FPackageName::DoesPackageExist(Target))
	{
		UE_LOG(LogTemp, Error, TEXT("[LoadingLevel] Supply a valid destination map or select Default Game Map in the Loading Definition data asset."));
		return false;
	}
	if (!Mode || World->IsInSeamlessTravel() || IsLoadingLevelMap(World->GetOutermost()->GetName())
		|| Target == Loading) return false;
	PendingDestination = Target;
	PendingTravelId = FGuid::NewGuid();
	ExpectedPlayers = 0;
	ExpectedParty.Reset();
	PendingBoardingParty.Reset();
	const bool bGatherBoardingParty = bIsMatchTravel && Definition->bEnableBoardingCutscene;
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Player = It->Get();
		if (!Player || !Player->PlayerState) continue;
		++ExpectedPlayers;
		if (bIsMatchTravel)
		{
			ExpectedParty.Add({ Player->PlayerState->GetPlayerId(), Player->PlayerState->GetPlayerName() });
		}
		if (bGatherBoardingParty)
		{
			const AASPlayerState* PlayerState = Player->GetPlayerState<AASPlayerState>();
			if (PlayerState && PlayerState->GetCharacterDefinition()) PendingBoardingParty.Add(PlayerState->GetCharacterDefinition());
		}
	}
	if (PendingBoardingParty.Num() != ExpectedPlayers || ExpectedPlayers > UASSessionSubsystem::MaxRoomPlayers)
		PendingBoardingParty.Reset();
	ExpectedPlayers = FMath::Max(1, ExpectedPlayers);
	const bool bOldSeamless = Mode->bUseSeamlessTravel;
	Mode->bUseSeamlessTravel = true;
	const FString URL = Loading + (World->GetNetMode() == NM_ListenServer ? TEXT("?listen") : TEXT(""));
	if (!World->ServerTravel(URL, true))
	{
		Mode->bUseSeamlessTravel = bOldSeamless;
		PendingDestination.Empty();
		PendingTravelId.Invalidate();
		ExpectedPlayers = 0;
		ExpectedParty.Reset();
		PendingBoardingParty.Reset();
		return false;
	}
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Lobby -> %s -> %s (%d players)"), *Loading, *Target, ExpectedPlayers);
	return true;
}

void UASLoadingFlowSubsystem::BeginLoadingLevelPreparation(const FString& DestinationMap, FGuid TravelId, float RetryIntervalSeconds,
	bool bHasBoardingScene)
{
	if (bPreparingInLoadingLevel && PreparationId == TravelId) return;
	if (!GetWorld() || !IsLoadingLevelMap(GetWorld()->GetOutermost()->GetName())) return;
	// Feature preparation starts only after entering the actual loading world.
	bActive = false;
	bBoardingPresentationPending = bHasBoardingScene;
	const FString NormalizedDestination = NormalizeMapName(DestinationMap);
	const UASLoadingDefinition* Definition = GetLoadingDefinition();
	// The game map loading screen gives bundled, map component, monster and skill PSOs the same wait budget.
	const bool bShouldWaitForPSO = !Definition || NormalizedDestination == Definition->DefaultGameMap.ToSoftObjectPath().GetLongPackageName();
	BeginLoading(NSLOCTEXT("ASLoading", "LevelTitle", "Preparing game"), RetryIntervalSeconds, bShouldWaitForPSO);
	bPreparingInLoadingLevel = true;
	bPreparationReported = false;
	PreparationDestination = NormalizedDestination;
	PreparationId = TravelId;
	Status.DestinationMap = PreparationDestination;
	Status.bInLoadingLevel = true;
	Publish();
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Preparation started IN %s for %s"), *GetWorld()->GetOutermost()->GetName(), *PreparationDestination);
	OnLoadingStarted.Broadcast();
	StartGrenadePreload();
	StartAmmoImpactPreload();
	BeginDestinationPreload();
}

void UASLoadingFlowSubsystem::FinishBoardingPresentation()
{
	if (!bBoardingPresentationPending) return;
	bBoardingPresentationPending = false;
	Publish();
}

void UASLoadingFlowSubsystem::StartGrenadePreload()
{
	const FSoftObjectPath& GrenadeDefinition = ASItemAssetLoading::GetGrenadeDefinitionPath();
	const FGuid Task = ASItemAssetLoading::AreLoaded({GrenadeDefinition}, /*bIncludeItemVisuals=*/ true)
		? FGuid() : BeginTask(NSLOCTEXT("ASLoading", "PreloadGrenade", "Preparing grenade assets..."), this);
	// The asset request logs missing dependencies. A failed optional resource should still let the match start.
	const bool bRequested = GrenadePreload.Request(GrenadeDefinition, FStreamableDelegate::CreateWeakLambda(this,
		[this, Task] { CompleteTask(Task); }), /*bIncludeItemVisuals=*/ true);
	if (!bRequested) CompleteTask(Task);
}

void UASLoadingFlowSubsystem::StartAmmoImpactPreload()
{
	ReleaseAmmoImpactPreload();
	const UWorld* World = GetWorld();
	const TSoftObjectPtr<UASAmmoCatalog> Asset = GetDefault<UASFrontendSettings>()->AmmoCatalog;
	if (!World || World->GetNetMode() == NM_DedicatedServer || Asset.IsNull()) return;

	const FGuid Task = BeginTask(NSLOCTEXT("ASLoading", "PreloadAmmoImpacts", "Preparing ammo effects..."), this);
	if (!Task.IsValid()) return;
	const bool bRequested = AmmoCatalogPreload.Request(Asset.ToSoftObjectPath(), FStreamableDelegate::CreateWeakLambda(this,
		[this, Asset, Task]
		{
			const UASAmmoCatalog* Catalog = Asset.Get();
			const UWorld* LoadingWorld = GetWorld();
			if (!Catalog || !LoadingWorld || !Tasks.Contains(Task))
			{
				CompleteTask(Task);
				return;
			}
			const bool bIncludeVolumes = FASAmmoImpactVisual::CanPlayVolume(*LoadingWorld);
			const bool bQueued = AmmoImpactPreload.Request(Catalog->GetImpactVisualPaths(bIncludeVolumes),
				FStreamableDelegate::CreateWeakLambda(this, [this, Asset, Task, bIncludeVolumes]
				{
					if (!Tasks.Contains(Task)) return;
					if (const UASAmmoCatalog* LoadedCatalog = Asset.Get(); bIncludeVolumes && LoadedCatalog)
					{
						LoadedCatalog->PrefetchVolumeImpacts();
					}
					CompleteTask(Task);
				}));
			if (!bQueued) CompleteTask(Task);
		}));
	if (!bRequested) CompleteTask(Task);
}

void UASLoadingFlowSubsystem::ReleaseAmmoImpactPreload()
{
	AmmoImpactPreload.Reset();
	AmmoCatalogPreload.Reset();
}

void UASLoadingFlowSubsystem::BeginDestinationPreload()
{
	ReleaseDestinationPreload();
	ReleaseMonsterPreload();
	PreloadTask = BeginTask(NSLOCTEXT("ASLoading", "PreloadMap", "Loading map..."), this);
	if (!PreloadTask.IsValid()) return;
	MonsterPreloadTask = BeginTask(NSLOCTEXT("ASLoading", "PreloadMonsters", "Preparing monsters..."), this);
	const UASLoadingDefinition* Definition = GetLoadingDefinition();
	bMonsterDestination = Definition && PreparationDestination == Definition->DefaultGameMap.ToSoftObjectPath().GetLongPackageName();
	PreloadedDestination = PreparationDestination;
	PreloadStartedAt = FPlatformTime::Seconds();
	// Loading world -> transition world -> destination: hold the references for at most these two switches.
	PreloadWorldChangesLeft = 2;
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Reading ahead %s"), *PreloadedDestination);
	QueueMapPackage(PreloadedDestination, true);
}

void UASLoadingFlowSubsystem::QueueMapPackage(const FString& PackagePath, bool bPersistentMap)
{
	if (!FPackageName::DoesPackageExist(PackagePath))
	{
		FailedReadAheadPackages.Add(PackagePath, bPersistentMap);
		UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Map package unavailable: %s"), *PackagePath);
		return;
	}
	++PendingPreloads;
	LoadPackageAsync(PackagePath, FLoadPackageAsyncDelegate::CreateUObject(this, &ThisClass::HandleMapPackagePreloaded,
		PreloadGeneration, bPersistentMap, PackagePath));
}

void UASLoadingFlowSubsystem::HandleMapPackagePreloaded(const FName&, UPackage* Package,
	EAsyncLoadingResult::Type Result, int32 Generation, bool bPersistentMap, FString PackagePath)
{
	// A cancelled or superseded read-ahead must not touch the current one.
	if (Generation != PreloadGeneration) return;
	--PendingPreloads;
	UWorld* LoadedWorld = Result == EAsyncLoadingResult::Succeeded && Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	if (LoadedWorld)
	{
		PreloadedMapObjects.Emplace(LoadedWorld);
		if (bPersistentMap)
		{
			bMonsterDestination |= FASMonsterPreloadRequest::FindGameModeDefaults(*LoadedWorld) != nullptr;
			if (!bMonsterDestination)
			{
				CompleteTask(MonsterPreloadTask);
				MonsterPreloadTask.Invalidate();
			}
			TSet<FString> Sublevels;
			for (const ULevelStreaming* Streaming : LoadedWorld->GetStreamingLevels())
			{
				if (!Streaming || !Streaming->ShouldBeAlwaysLoaded()) continue;
				const FString SubLevel = Streaming->GetWorldAssetPackageName();
				if (SubLevel.IsEmpty())
				{
					Fail(NSLOCTEXT("ASLoading", "InvalidSubLevel", "The destination has an invalid always-loaded sublevel."));
					return;
				}
				Sublevels.Add(SubLevel);
			}
			ReadAheadSublevels = Sublevels.Num();
			for (const FString& SubLevel : Sublevels) QueueMapPackage(SubLevel, false);
		}
	}
	else
	{
		FailedReadAheadPackages.Add(PackagePath, bPersistentMap);
		UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Could not read ahead %s"), *PackagePath);
	}
	if (PendingPreloads == 0 && FailedReadAheadPackages.IsEmpty())
	{
		StartMonsterPreload();
		FinishDestinationPreload();
	}
}

void UASLoadingFlowSubsystem::FinishDestinationPreload()
{
	if (!PreloadTask.IsValid()) return;
	const FGuid Task = PreloadTask;
	PreloadTask.Invalidate();
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Read-ahead finished (done): %d map packages in %.1fs"),
		PreloadedMapObjects.Num(), FPlatformTime::Seconds() - PreloadStartedAt);
	if (bWaitForPSO && !IsRunningDedicatedServer() && FApp::CanEverRender())
	{
		CollectDestinationPSOComponents();
		NextDestinationPSOCheckAt = FPlatformTime::Seconds();
	}
	CompleteTask(Task);
}

void UASLoadingFlowSubsystem::ReleaseDestinationPreload()
{
	++PreloadGeneration;
	PendingPreloads = 0;
	ReadAheadSublevels = INDEX_NONE;
	PersistentMapProgress = 0.0f;
	NextMapProgressPollAt = 0.0;
	PreloadWorldChangesLeft = 0;
	ReleaseReadAheadAt = 0;
	PreloadTask.Invalidate();
	PreloadedDestination.Empty();
	ReleaseDestinationPSOComponents();
	PreloadedMapObjects.Reset();
	FailedReadAheadPackages.Reset();
}

void UASLoadingFlowSubsystem::CollectDestinationPSOComponents()
{
	// The persistent level of each read-ahead world has already had its components PostLoad.
	TArray<UPrimitiveComponent*> Components;
	for (const TStrongObjectPtr<UWorld>& MapWorld : PreloadedMapObjects)
	{
		const ULevel* Level = MapWorld ? MapWorld->PersistentLevel.Get() : nullptr;
		if (!Level) continue;
		for (const AActor* Actor : Level->Actors)
		{
			if (!Actor) continue;
			Actor->GetComponents(Components);
			for (UPrimitiveComponent* Component : Components) DestinationPSOComponents.Add(Component);
		}
	}
	DestinationPSOTotal = DestinationPSOComponents.Num();
}

void UASLoadingFlowSubsystem::UpdateDestinationPSOs(double Now)
{
	Status.PendingPSOs = 0;
	if (!bWaitForPSO || IsRunningDedicatedServer() || !FApp::CanEverRender()) return;

	if (NextDestinationPSOCheckAt > 0 && Now >= NextDestinationPSOCheckAt)
	{
		DestinationPSOComponents.RemoveAllSwap([](const TWeakObjectPtr<UPrimitiveComponent>& Component)
		{
			// Checking priority on a component that never requested PSOs fails an engine ensure.
			UPrimitiveComponent* Primitive = Component.Get();
			return !Primitive || !Primitive->GetPSOPrecacheComponentData().IsPSOPrecacheCalled()
				|| !Primitive->CheckPSOPrecachingAndBoostPriority(EPSOPrecachePriority::High);
		});
		NextDestinationPSOCheckAt = Now + 0.25;
		if (DestinationPSOComponents.IsEmpty())
		{
			UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Game map component PSOs ready: %d components in %.1fs"),
				DestinationPSOTotal, Now - StartedAt);
			ReleaseDestinationPSOComponents();
		}
	}

	const int64 PendingBundledPSOs = FShaderPipelineCache::IsPrecompiling() ? FShaderPipelineCache::NumPrecompilesRemaining() : 0;
	const int32 PendingComponents = DestinationPSOComponents.Num();
	Status.PendingPSOs = static_cast<int32>(FMath::Min<int64>(PendingBundledPSOs + PendingComponents, MAX_int32));
}

void UASLoadingFlowSubsystem::ReleaseDestinationPSOComponents()
{
	DestinationPSOComponents.Reset();
	DestinationPSOTotal = 0;
	NextDestinationPSOCheckAt = 0;
	Status.PendingPSOs = 0;
}

void UASLoadingFlowSubsystem::RetryFailedPreloads(double Now)
{
	const bool bRetryMap = !FailedReadAheadPackages.IsEmpty();
	if (Now < NextPreloadRetryAt || (!bRetryMap && !bMonsterPreloadFailed)) return;
	NextPreloadRetryAt = Now + PreloadRetryInterval;

	if (bRetryMap)
	{
		TMap<FString, bool> Packages = MoveTemp(FailedReadAheadPackages);
		FailedReadAheadPackages.Reset();
		for (const auto& Package : Packages)
		{
			UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Retrying map package %s"), *Package.Key);
			QueueMapPackage(Package.Key, Package.Value);
		}
		return;
	}

	bMonsterPreloadFailed = false;
	MonsterPreload.Reset();
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Retrying monster preload for %s"), *PreparationDestination);
	StartMonsterPreload();
}

void UASLoadingFlowSubsystem::TickFrontendReadAhead(double Now)
{
	if (bFrontendReadAheadStarted) return;
	const UWorld* World = GetWorld();
	// PIE travels to a UEDPIE_ copy of the map, so the read-ahead world could not be reused there.
	if (bActive || bAwaitingMatchStart || !World || World->GetNetMode() == NM_DedicatedServer || World->IsPlayInEditor()
		|| !World->HasBegunPlay() || World->IsInSeamlessTravel() || !World->GetAuthGameMode<AASHubMainMenuGameMode>())
	{
		MenuReadyAt = 0;
		return;
	}
	if (MenuReadyAt == 0) MenuReadyAt = Now;
	const UASLoadingDefinition* Definition = GetLoadingDefinition();
	if (!Definition || Definition->FrontendReadAheadDelaySeconds < 0.f
		|| Now - MenuReadyAt < Definition->FrontendReadAheadDelaySeconds) return;

	const TSoftObjectPtr<UWorld>& LobbyMap = GetDefault<UASFrontendSettings>()->PrivateLobbyMap;
	if (LobbyMap.IsNull()) return;
	FrontendLobbyMap = NormalizeMapName(LobbyMap.ToSoftObjectPath().GetLongPackageName());
	if (FrontendLobbyMap.IsEmpty()) return;
	bFrontendReadAheadStarted = true;
	FrontendReadAheadStartedAt = Now;
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Read-ahead started in the menu for %s"), *FrontendLobbyMap);
	QueueFrontendReadAheadPackage(FrontendLobbyMap);
}

void UASLoadingFlowSubsystem::QueueFrontendReadAheadPackage(const FString& PackagePath)
{
	if (!FPackageName::DoesPackageExist(PackagePath))
	{
		UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Read-ahead package unavailable: %s"), *PackagePath);
		return;
	}
	const bool bPersistentMap = PackagePath == FrontendLobbyMap;
	++FrontendReadAheadPending;
	LoadPackageAsync(PackagePath, FLoadPackageAsyncDelegate::CreateUObject(this, &ThisClass::HandleFrontendReadAheadPackage,
		FrontendReadAheadGeneration, bPersistentMap));
}

void UASLoadingFlowSubsystem::HandleFrontendReadAheadPackage(const FName& PackageName, UPackage* Package,
	EAsyncLoadingResult::Type Result, int32 Generation, bool bPersistentMap)
{
	if (Generation != FrontendReadAheadGeneration) return;
	UWorld* LoadedWorld = Result == EAsyncLoadingResult::Succeeded && Package ? UWorld::FindWorldInPackage(Package) : nullptr;
	if (LoadedWorld)
	{
		FrontendLobbyWorlds.Emplace(LoadedWorld);
		if (bPersistentMap)
		{
			TSet<FString> Sublevels;
			for (const ULevelStreaming* Streaming : LoadedWorld->GetStreamingLevels())
			{
				if (!Streaming || !Streaming->ShouldBeAlwaysLoaded()) continue;
				const FString SubLevel = Streaming->GetWorldAssetPackageName();
				if (!SubLevel.IsEmpty() && SubLevel != FrontendLobbyMap) Sublevels.Add(SubLevel);
			}
			for (const FString& SubLevel : Sublevels) QueueFrontendReadAheadPackage(SubLevel);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Read-ahead failed for %s"), *PackageName.ToString());
	}
	if (--FrontendReadAheadPending > 0) return;
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Lobby read-ahead finished in %.1fs"), FPlatformTime::Seconds() - FrontendReadAheadStartedAt);
}

bool UASLoadingFlowSubsystem::HasLobbyPreparationTimedOut(double Now) const
{
	if (LobbyArrivedAt == 0) return false;
	const UASLoadingDefinition* Definition = GetLoadingDefinition();
	if (!Definition) Definition = GetDefault<UASLoadingDefinition>();
	return Now - LobbyArrivedAt >= Definition->LobbyPreparationMaxWaitSeconds;
}

void UASLoadingFlowSubsystem::TickLobbyPreparation(double Now)
{
	if (LobbyArrivedAt == 0) return;
	const bool bTimedOut = HasLobbyPreparationTimedOut(Now);
	if (bTimedOut && !bLobbySkillTimeoutLogged)
	{
		const ULocalPlayer* Player = GetGameInstance()->GetFirstGamePlayer();
		const UASSkillSettingsSubsystem* Skills = Player ? Player->GetSubsystem<UASSkillSettingsSubsystem>() : nullptr;
		if (Skills && Skills->IsSkillPreloadRunning())
		{
			bLobbySkillTimeoutLogged = true;
			UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Skill preload continues in the background after %.1fs in the lobby"),
				Now - LobbyArrivedAt);
		}
	}
}

void UASLoadingFlowSubsystem::ReleaseFrontendReadAhead(const TCHAR* Reason)
{
	if (!FrontendLobbyWorlds.IsEmpty() || FrontendReadAheadPending > 0)
		UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Frontend read-ahead released: %s"), Reason);
	++FrontendReadAheadGeneration;
	FrontendReadAheadPending = 0;
	FrontendLobbyMap.Reset();
	MenuReadyAt = 0;
	FrontendReadAheadStartedAt = 0;
	bFrontendReadAheadStarted = false;
	FrontendLobbyWorlds.Reset();
}

void UASLoadingFlowSubsystem::StartMonsterPreload()
{
	if (!MonsterPreloadTask.IsValid()) return;
	if (!bMonsterDestination)
	{
		CompleteTask(MonsterPreloadTask);
		MonsterPreloadTask.Invalidate();
		return;
	}
	MonsterPreloadDestination = PreloadedDestination;
	MonsterPreloadWorldChangesLeft = 2;
	FASMonsterPreloadRequest::FOnFinished OnFinished =
		FASMonsterPreloadRequest::FOnFinished::CreateUObject(this, &ThisClass::HandleMonsterPreloadFinished, PreparationId);
	TArray<UWorld*> Worlds;
	Worlds.Reserve(PreloadedMapObjects.Num());
	for (const TStrongObjectPtr<UWorld>& World : PreloadedMapObjects) Worlds.Add(World.Get());
	const TSharedRef<FASMonsterPreloadRequest> Request = MakeShared<FASMonsterPreloadRequest>();
	MonsterPreload = Request;
	Request->Start(*Worlds[0], Worlds, MoveTemp(OnFinished));
}

void UASLoadingFlowSubsystem::HandleMonsterPreloadFinished(const FString& FailedAsset, FGuid TravelId)
{
	if (TravelId != PreparationId || !MonsterPreloadTask.IsValid()) return;
	if (!FailedAsset.IsEmpty())
	{
		bMonsterPreloadFailed = true;
		UE_LOG(LogTemp, Warning, TEXT("[MonsterPreload] %s: queued retry after failing to resolve %s"), *PreparationDestination, *FailedAsset);
		return;
	}
	const FGuid Task = MonsterPreloadTask;
	MonsterPreloadTask.Invalidate();
	UE_LOG(LogTemp, Log, TEXT("[MonsterPreload] Ready for %s (%d asset paths, %d Mass configs, %d materials, %d Niagara systems)"),
		*MonsterPreloadDestination, MonsterPreload->GetAssetCount(), MonsterPreload->GetMassConfigs().Num(),
		MonsterPreload->GetMaterialCount(), MonsterPreload->GetNiagaraSystemCount());
	CompleteTask(Task);
}

void UASLoadingFlowSubsystem::ReleaseMonsterPreload()
{
	MonsterPreloadTask.Invalidate();
	MonsterPreloadDestination.Reset();
	PreparedMonsterWorld.Reset();
	MonsterPreloadWorldChangesLeft = 0;
	bMonsterDestination = false;
	bMonsterPreloadFailed = false;
	MonsterPreload.Reset();
}

const TArray<const UMassEntityConfigAsset*>* UASLoadingFlowSubsystem::GetPreparedMassConfigs(const UWorld& World) const
{
	return GetPreparedMonsterPreload(World) ? &MonsterPreload->GetMassConfigs() : nullptr;
}

TSharedPtr<FASMonsterPreloadRequest> UASLoadingFlowSubsystem::GetPreparedMonsterPreload(const UWorld& World) const
{
	return MonsterPreload && MonsterPreload->IsReady()
		&& NormalizeMapName(World.GetOutermost()->GetName()) == MonsterPreloadDestination
		? MonsterPreload : nullptr;
}

bool UASLoadingFlowSubsystem::IsAwaitingDestination(const UWorld& World) const
{
	return bAwaitingMatchStart && NormalizeMapName(World.GetOutermost()->GetName()) == AwaitDestination;
}

void UASLoadingFlowSubsystem::ReportLoadingLevelFailure(const FText& Error)
{
	if (Status.Phase != EASLoadingPhase::Failed) Fail(Error);
}

void UASLoadingFlowSubsystem::HandleWorldChanged(UGameInstance* Instance, UWorld* OldWorld, UWorld* NewWorld)
{
	if (Instance != GetGameInstance() || OldWorld == NewWorld) return;
	if (MonsterPreload)
	{
		if (OldWorld && PreparedMonsterWorld.Get() == OldWorld)
		{
			ReleaseMonsterPreload();
		}
		else if (NewWorld && GetPreparedMassConfigs(*NewWorld))
		{
			PreparedMonsterWorld = NewWorld;
		}
		else if (--MonsterPreloadWorldChangesLeft <= 0)
		{
			ReleaseMonsterPreload();
		}
	}
	// The engine owns the read-ahead world once it becomes the current one. Until then the references must
	// survive the transition world; never hold them past the destination, or the next travel could not unload it.
	// Releasing also invalidates read-ahead callbacks that are still in flight.
	if (!PreloadedDestination.IsEmpty())
	{
		const bool bArrived = NewWorld && NormalizeMapName(NewWorld->GetOutermost()->GetName()) == PreloadedDestination;
		if (bArrived || --PreloadWorldChangesLeft <= 0) ReleaseDestinationPreload();
	}
	const bool bPrivateLobby = AASPrivateLobbyGameMode::IsPrivateLobby(NewWorld);
	LobbyArrivedAt = bPrivateLobby ? FPlatformTime::Seconds() : 0;
	bLobbySkillTimeoutLogged = false;
	// Hard travel clears the world first. Keep the lobby read-ahead until a destination is installed.
	if (NewWorld && (bFrontendReadAheadStarted || MenuReadyAt > 0))
	{
		const FString PackageName = NewWorld->GetOutermost()->GetName();
		const FString Map = NormalizeMapName(PackageName);
		if (bPrivateLobby || Map == FrontendLobbyMap) ReleaseFrontendReadAhead(TEXT("arrived in the lobby"));
		else if (!PackageName.StartsWith(TEXT("/Temp/")) && !IsLoadingLevelMap(PackageName)
			&& Map != GetDefault<UGameMapsSettings>()->TransitionMap.GetLongPackageName())
			ReleaseFrontendReadAhead(TEXT("traveled elsewhere"));
	}
	if (!OldWorld || !IsLoadingLevelMap(OldWorld->GetOutermost()->GetName())) return;
	ReleaseDestinationPSOComponents();
	const bool bCompleted = bPreparingInLoadingLevel && bPreparationReported && Tasks.IsEmpty();
	if (bCompleted && !PreloadedDestination.IsEmpty())
		ReleaseReadAheadAt = FPlatformTime::Seconds() + PreloadRetryInterval + 30.0;
	bActive = false;
	bPreparingInLoadingLevel = false;
	bPreparationReported = false;
	Tasks.Empty();
	TaskOrder.Reset();
	Status.bInLoadingLevel = false;
	PendingDestination.Empty();
	PendingTravelId.Invalidate();
	ExpectedPlayers = 0;
	ExpectedParty.Reset();
	PendingBoardingParty.Reset();
	bBoardingPresentationPending = false;
	if (bCompleted && !IsRunningDedicatedServer())
	{
		// The destination still has to be attached to the world on each machine, at each machine's own speed.
		// Keep the screen until the server starts the match so nobody sees the game before the others.
		bAwaitingMatchStart = true;
		AwaitDestination = PreparationDestination;
		AwaitStartedAt = FPlatformTime::Seconds();
		MatchStartSeenAt = 0;
		RenderWaitStartedAt = 0;
		PersonalLobbyArrivedAt = 0;
		bAssetCompileWaitWarned = false;
		Status.Phase = EASLoadingPhase::Traveling;
		Status.Message = FText::GetEmpty();
		for (FASLoadingMember& Member : LoadingParty)
			Member.SetTravelStage(EASLoadingMemberStage::Traveling, FASLoadingMember::TravelingProgress);
		Publish();
		UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Left loading world; screen stays until the match starts in %s"), *AwaitDestination);
		return;
	}
	if (!bCompleted)
	{
		ReleaseDestinationPreload();
		ReleaseMonsterPreload();
		GrenadePreload.Reset();
		ReleaseAmmoImpactPreload();
	}
	Status.Phase = bCompleted ? EASLoadingPhase::Completed : EASLoadingPhase::Cancelled;
	GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()->HideLoadingScreen();
	Publish();
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Left loading world; screen closed"));
	if (bCompleted) OnLoadingCompleted.Broadcast();
}

void UASLoadingFlowSubsystem::TickAwaitMatchStart(const double Now)
{
	const UWorld* World = GetWorld();
	const bool bInDestination = World && !World->IsInSeamlessTravel() && IsAwaitingDestination(*World);
	const bool bPersonalLobby = bInDestination && AASPrivateLobbyGameMode::IsPrivateLobby(World);
	const auto* Definition = GetLoadingDefinition() ? GetLoadingDefinition() : GetDefault<UASLoadingDefinition>();
	// The transition world carries the loading level's game state; only the destination's state counts.
	if (!bInDestination) return;
	if (bPersonalLobby)
	{
		Status.Phase = EASLoadingPhase::Preparing;
		Status.Title = NSLOCTEXT("ASLoading", "PersonalLobby", "로비 준비 중");
		Status.Message = NSLOCTEXT("ASLoading", "LobbyAppearance", "캐릭터를 준비하고 있습니다.");
		Status.PendingPSOs = FShaderPipelineCache::NumPrecompilesRemaining();
		const auto* Player = GetGameInstance()->GetFirstLocalPlayerController();
		const auto* Character = Player ? Cast<AASPlayerCharacter>(Player->GetPawn()) : nullptr;
		const bool bBegunPlay = World->HasBegunPlay();
		const bool bVisualReady = Character && Character->IsVisualReady();
		// Bundled PSOs can continue compiling after the private lobby opens.
		const bool bReady = bBegunPlay && bVisualReady;
		if (PersonalLobbyArrivedAt == 0) PersonalLobbyArrivedAt = Now;
		if (!bReady && Now - PersonalLobbyArrivedAt >= FMath::Max(0.f, Definition->PersonalLobbyMaxWaitSeconds))
		{
			UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Personal lobby wait timed out (begun play: %d, character: %d, visual ready: %d), pending PSOs: %d"),
				bBegunPlay, Character != nullptr, bVisualReady, Status.PendingPSOs);
			EndAwaitMatchStart(TEXT("personal lobby wait timed out"));
			return;
		}
		if (!bReady) MatchStartSeenAt = 0;
		else if (MatchStartSeenAt == 0) MatchStartSeenAt = Now;
		// Give newly applied components and animation a quiet frame interval.
		if (bReady && Now - MatchStartSeenAt >= FMath::Max(0.f, Definition->ReadyQuietSeconds)) EndAwaitMatchStart(TEXT("personal lobby appearance ready"));
		else Publish();
		return;
	}
	const AGameStateBase* GameState = World->GetGameState();
	if (GameState && !LoadingParty.IsEmpty())
	{
		for (const APlayerState* PlayerState : GameState->PlayerArray)
		{
			const auto* Player = Cast<AASPlayerState>(PlayerState);
			if (!Player || Player->GetArrivedLoadingTravelId() != PreparationId) continue;
			if (FASLoadingMember* Member = LoadingParty.FindByPredicate([Player](const FASLoadingMember& Entry)
				{ return Entry.PlayerId == Player->GetPlayerId(); }))
			{
				Member->SetTravelStage(EASLoadingMemberStage::Arrived, FASLoadingMember::ArrivedProgress);
			}
		}
	}
	if (!GameState || !GameState->HasMatchStarted())
	{
		Status.Phase = EASLoadingPhase::WaitingForPlayers;
		Status.Message = NSLOCTEXT("ASLoading", "WaitForMatch", "Waiting for the match to start.");
		Publish();
		return;
	}
	if (const UASMonsterAssetPreloadSubsystem* Preload = World->GetSubsystem<UASMonsterAssetPreloadSubsystem>();
		Preload && Preload->IsPreparingInitialAssets())
	{
		Status.Phase = EASLoadingPhase::Preparing;
		Status.Message = NSLOCTEXT("ASLoading", "PreloadMonsters", "Preparing monsters...");
		Publish();
		return;
	}
	if (MatchStartSeenAt == 0) MatchStartSeenAt = Now;
	const APlayerController* LocalPlayer = GetGameInstance()->GetFirstLocalPlayerController();
	if ((LocalPlayer && LocalPlayer->GetPawn()) || Now - MatchStartSeenAt >= FMath::Max(0.f, Definition->MatchPawnWaitSeconds))
	{
		if (RenderWaitStartedAt == 0) RenderWaitStartedAt = Now;

#if WITH_EDITOR
		const int32 PendingAssets = FAssetCompilingManager::Get().GetNumRemainingAssets();
		if (PendingAssets > 0)
		{
			if (Now - RenderWaitStartedAt < FMath::Max(0.f, Definition->MatchAssetCompileWaitSeconds))
			{
				Status.Phase = EASLoadingPhase::Preparing;
				Status.Title = NSLOCTEXT("ASLoading", "PrepareMapVisuals", "맵 준비 중");
				Status.Message = FText::Format(NSLOCTEXT("ASLoading", "CompilingAssets", "텍스처와 메시를 준비하고 있습니다. ({0})"),
					FText::AsNumber(PendingAssets));
				Publish();
				return;
			}
			if (!bAssetCompileWaitWarned)
			{
				bAssetCompileWaitWarned = true;
				UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Asset compile wait timed out (%d remaining)"), PendingAssets);
			}
		}
#else
		const int32 PendingAssets = 0;
#endif

		UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Render wait %.1fs (assets %d)"), Now - RenderWaitStartedAt, PendingAssets);
		EndAwaitMatchStart(TEXT("match render wait finished"));
	}
	else
	{
		Status.Phase = EASLoadingPhase::Preparing;
		Status.Title = NSLOCTEXT("ASLoading", "WaitForPawn", "플레이어 캐릭터 준비 중");
		Status.Message = FText::GetEmpty();
		Publish();
	}
}

void UASLoadingFlowSubsystem::EndAwaitMatchStart(const TCHAR* Reason)
{
	if (!bAwaitingMatchStart) return;
	bAwaitingMatchStart = false;
	ReleaseAmmoImpactPreload();
	UE_LOG(LogTemp, Log, TEXT("[LoadingLevel] Screen closed in %s after %.1fs (%s)"),
		*AwaitDestination, FPlatformTime::Seconds() - AwaitStartedAt, Reason);
	AwaitDestination.Empty();
	Status.Phase = EASLoadingPhase::Completed;
	Status.Message = FText::GetEmpty();
	Publish();
	OnLoadingCompleted.Broadcast();
}

FGuid UASLoadingFlowSubsystem::BeginTask(FText Label, UObject* Owner)
{
	check(IsInGameThread());
	if (!bActive || !bPreparingInLoadingLevel || !GetWorld()
		|| !IsLoadingLevelMap(GetWorld()->GetOutermost()->GetName())) return {};
	const FGuid Id = FGuid::NewGuid();
	Tasks.Add(Id, { Label, Owner ? Owner : this });
	TaskOrder.Add(Id);
	ReadySince = 0;
	bPreparationReported = false;
	return Id;
}

void UASLoadingFlowSubsystem::CompleteTask(FGuid TaskId)
{
	check(IsInGameThread());
	if (Tasks.Remove(TaskId) > 0)
	{
		TaskOrder.Remove(TaskId);
		++CompletedTasks;
	}
}

void UASLoadingFlowSubsystem::FailTask(FGuid TaskId, FText Error)
{
	check(IsInGameThread());
	if (Tasks.Contains(TaskId)) Fail(Error);
}

void UASLoadingFlowSubsystem::Fail(const FText& Error)
{
	bActive = false;
	bBoardingPresentationPending = false;
	Status.Phase = EASLoadingPhase::Failed;
	Status.Message = Error;
	Tasks.Empty();
	TaskOrder.Reset();
	ReleaseDestinationPreload();
	ReleaseMonsterPreload();
	GrenadePreload.Reset();
	ReleaseAmmoImpactPreload();
	UE_LOG(LogTemp, Warning, TEXT("[Loading] %s"), *Error.ToString());
	Publish();
	OnLoadingFailed.Broadcast(Error);
}

void UASLoadingFlowSubsystem::CancelLoading()
{
	check(IsInGameThread());
	bActive = false;
	bAwaitingMatchStart = false;
	AwaitDestination.Empty();
	Tasks.Empty();
	TaskOrder.Reset();
	ReleaseDestinationPreload();
	ReleaseMonsterPreload();
	GrenadePreload.Reset();
	ReleaseAmmoImpactPreload();
	Status.Phase = EASLoadingPhase::Cancelled;
	bPreparingInLoadingLevel = false;
	bPreparationReported = false;
	PreparationDestination.Empty();
	PreparationId.Invalidate();
	PendingDestination.Empty();
	PendingTravelId.Invalidate();
	ExpectedPlayers = 0;
	ExpectedParty.Reset();
	LoadingParty.Reset();
	PendingBoardingParty.Reset();
	bBoardingPresentationPending = false;
	Status.bInLoadingLevel = false;
	GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()->HideLoadingScreen();
	Publish();
}

void UASLoadingFlowSubsystem::AbortForTravelFailure()
{
	ReleaseFrontendReadAhead(TEXT("travel failed"));
	CancelLoading();
}

void UASLoadingFlowSubsystem::ReturnToMainMenu()
{
	CancelLoading();
	if (UWorld* World = GetWorld(); World && World->GetNetMode() != NM_Standalone)
	{
		GetGameInstance()->GetSubsystem<UASSessionSubsystem>()->LeaveRoom();
		return;
	}
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*UGameMapsSettings::GetGameDefaultMap()));
}

void UASLoadingFlowSubsystem::Publish()
{
	Status.PendingTasks = Tasks.Num();
	if (const auto* State = Status.bInLoadingLevel && GetWorld() ? GetWorld()->GetGameState<AASLoadingLevelGameState>() : nullptr;
		State && State->TravelId == PreparationId)
	{
		LoadingParty = State->LoadingParty;
		if (Status.Phase == EASLoadingPhase::Traveling)
		{
			for (FASLoadingMember& Member : LoadingParty)
				Member.SetTravelStage(EASLoadingMemberStage::Traveling, FASLoadingMember::TravelingProgress);
		}
	}
	GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()->UpdateLoadingStatus(
		Status, LocalStage, bBoardingPresentationPending, LoadingParty);
	OnStatusChanged.Broadcast(Status);
}

void UASLoadingFlowSubsystem::UpdatePreparationStatus()
{
	Status.Phase = EASLoadingPhase::Preparing;
	if (bPreparationReported)
	{
		LocalStage = EASLoadingMemberStage::Ready;
		Status.Phase = EASLoadingPhase::WaitingForPlayers;
		Status.Message = NSLOCTEXT("ASLoading", "WaitingPlayers", "Waiting for all players...");
	}
	else if (PreloadTask.IsValid())
	{
		LocalStage = EASLoadingMemberStage::ReadingMap;
		Status.Message = NSLOCTEXT("ASLoading", "PreloadMap", "Loading map...");
	}
	else if (!TaskOrder.IsEmpty())
	{
		LocalStage = EASLoadingMemberStage::PreparingAssets;
		Status.Message = Tasks.FindChecked(TaskOrder[0]).Label;
	}
	else if (Status.PendingPSOs > 0)
	{
		LocalStage = EASLoadingMemberStage::PreparingRendering;
		Status.Message = NSLOCTEXT("ASLoading", "Rendering", "Preparing rendering...");
	}
	else
	{
		LocalStage = EASLoadingMemberStage::Finishing;
		Status.Message = FText::GetEmpty();
	}
}

void UASLoadingFlowSubsystem::UpdateLocalProgress(double Now)
{
	// Count completed preparation tasks and submitted PSOs. Map I/O also reports partial progress.
	// Reserve the final portion for readiness and the server-confirmed destination arrival.
	float MapFraction = 0.0f;
	if (PreloadTask.IsValid())
	{
		if (ReadAheadSublevels == INDEX_NONE)
		{
			if (Now >= NextMapProgressPollAt)
			{
				const float PackagePercent = GetAsyncLoadPercentage(FName(*PreloadedDestination));
				PersistentMapProgress = FMath::Max(PersistentMapProgress, FMath::Clamp(PackagePercent / 100.0f, 0.0f, 1.0f));
				NextMapProgressPollAt = Now + 0.25;
			}
			MapFraction = 0.5f * PersistentMapProgress;
		}
		else if (ReadAheadSublevels > 0)
		{
			MapFraction = 0.5f + 0.5f * (ReadAheadSublevels - PendingPreloads - FailedReadAheadPackages.Num()) / ReadAheadSublevels;
		}
	}
	PeakPendingPSOs = FMath::Max(PeakPendingPSOs, Status.PendingPSOs);
	float RenderingFraction = 0.0f;
	// The map packages can reveal new component PSOs when their read-ahead completes.
	if (!bWaitForPSO || !PreloadTask.IsValid())
	{
		RenderingFraction = PeakPendingPSOs > 0
			? 1.0f - static_cast<float>(Status.PendingPSOs) / PeakPendingPSOs
			: (Tasks.IsEmpty() ? 1.0f : 0.0f);
	}
	const int32 TotalUnits = CompletedTasks + Tasks.Num() + 1;
	const int32 Maximum = FASLoadingMember::ReadyProgress - 1;
	const int32 Percent = FMath::RoundToInt(Maximum * (CompletedTasks + MapFraction + RenderingFraction) / TotalUnits);
	LocalProgress = static_cast<uint8>(FMath::Clamp(Percent, static_cast<int32>(LocalProgress), Maximum));
}

bool UASLoadingFlowSubsystem::Tick(float DeltaSeconds)
{
	const double Now = FPlatformTime::Seconds();
	// Last resort: never keep read-ahead worlds referenced if the travel that should consume them never happens.
	if (ReleaseReadAheadAt > 0 && Now >= ReleaseReadAheadAt) ReleaseDestinationPreload();
	TickFrontendReadAhead(Now);
	TickLobbyPreparation(Now);
	// The early travel overlay has no owner until the loading level starts; drop it if the travel stopped first.
	if (Status.Phase == EASLoadingPhase::Traveling && !bActive && !bAwaitingMatchStart)
	{
		const UWorld* World = GetWorld();
		if (World && !World->IsInSeamlessTravel() && !IsLoadingLevelMap(World->GetOutermost()->GetName()))
		{
			UE_LOG(LogTemp, Warning, TEXT("[LoadingLevel] Travel to the loading level stopped; hiding the overlay"));
			Status.Phase = EASLoadingPhase::Idle;
			Publish();
		}
	}
	if (bAwaitingMatchStart)
	{
		TickAwaitMatchStart(Now);
		return true;
	}
	if (!bActive) return true;
	const UWorld* LoadingWorld = GetWorld();
	if (!LoadingWorld || !IsLoadingLevelMap(LoadingWorld->GetOutermost()->GetName())) return true;
	if (bPreparationReported && LoadingWorld->IsInSeamlessTravel())
	{
		Status.Phase = EASLoadingPhase::Traveling;
		Status.Message = FText::GetEmpty();
		Publish();
		return true;
	}
	RetryFailedPreloads(Now);
	if (const TSharedPtr<FASMonsterPreloadRequest> Request = MonsterPreload)
	{
		Request->TickPresentation(*LoadingWorld);
	}
	if (!bActive || GetWorld() != LoadingWorld) return true;
	for (const auto& Task : Tasks)
	{
		if (!Task.Value.Owner.IsValid())
		{
			Fail(NSLOCTEXT("ASLoading", "OwnerLost", "A required loading task lost its owner."));
			return true;
		}
	}
	UpdateDestinationPSOs(Now);
	const bool bReady = Tasks.IsEmpty() && Status.PendingPSOs == 0;
	if (!bReady) ReadySince = 0;
	else if (ReadySince == 0) ReadySince = Now;
	// Keep the overlay through a short quiet interval for component registration and PSO submission.
	const auto* Definition = GetLoadingDefinition() ? GetLoadingDefinition() : GetDefault<UASLoadingDefinition>();
	const float MinimumSeconds = FMath::Max(0.f, Definition->MinimumPreparationSeconds);
	bPreparationReported = bReady
		&& Now - ReadySince >= FMath::Max(0.f, Definition->ReadyQuietSeconds)
		&& Now - StartedAt >= MinimumSeconds;
	UpdatePreparationStatus();
	if (!LoadingParty.IsEmpty()) UpdateLocalProgress(Now);
	Publish();
	return true;
}
