#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Core/Loading/ASLoadingMember.h"
#include "Items/Data/ASItemAssetLoading.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "ASLoadingFlowSubsystem.generated.h"

class UASLoadingDefinition;
class UASCharacterDefinition;
class FASMonsterPreloadRequest;
class UMassEntityConfigAsset;
class UPackage;
class UPrimitiveComponent;

UENUM(BlueprintType)
enum class EASLoadingPhase : uint8 { Idle, Traveling, Preparing, Completed, Failed, Cancelled, WaitingForPlayers };

USTRUCT(BlueprintType)
struct FASLoadingStatus
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EASLoadingPhase Phase = EASLoadingPhase::Idle;
	UPROPERTY(BlueprintReadOnly) FText Title;
	UPROPERTY(BlueprintReadOnly) FText Message;
	UPROPERTY(BlueprintReadOnly) int32 PendingPSOs = 0;
	UPROPERTY(BlueprintReadOnly) int32 PendingTasks = 0;
	UPROPERTY(BlueprintReadOnly) FString DestinationMap;
	UPROPERTY(BlueprintReadOnly) bool bInLoadingLevel = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASLoadingStatusChanged, const FASLoadingStatus&, Status);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASLoadingStarted);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASLoadingCompleted);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASLoadingFailed, FText, Error);

/**
 * Preparation barrier in the loading level. Callers own their asynchronous work. Game-thread API.
 * The destination map itself is read ahead here, and the screen stays up in the destination until the
 * server starts the match, so every player sees the game at the same moment.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASLoadingFlowSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	/** Authority only: lobby -> loading level -> destination, preserving the current network session. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Loading|Travel")
	bool TravelThroughLoadingLevel(const FString& DestinationMap);
	bool TravelToMatchThroughLoadingLevel(const FString& DestinationMap);
	UFUNCTION(BlueprintPure, Category="Loading") UASLoadingDefinition* GetLoadingDefinition() const;
	UFUNCTION(BlueprintPure, Category="Loading|Travel") FString GetDestinationMap() const { return Status.DestinationMap; }
	UFUNCTION(BlueprintPure, Category="Loading|Travel") bool IsPreparingInLoadingLevel() const { return bPreparingInLoadingLevel; }
	/** Gates the private lobby's ready and start buttons while skill preload is within its time limit. */
	bool IsLobbyPreparationReady() const;
	UFUNCTION(BlueprintPure, Category="Loading|Travel") bool IsLoadingLevelPrepared() const { return bActive && bPreparingInLoadingLevel && bPreparationReported; }
	/** Register during OnLoadingStarted, BEFORE async work. Outside preparation returns an invalid ID. */
	UFUNCTION(BlueprintCallable, Category="Loading") FGuid BeginTask(FText Label, UObject* Owner);
	UFUNCTION(BlueprintCallable, Category="Loading") void CompleteTask(FGuid TaskId);
	UFUNCTION(BlueprintCallable, Category="Loading") void FailTask(FGuid TaskId, FText Error);
	/** Cancels the screen barrier, not the callers' operations or an engine travel. */
	UFUNCTION(BlueprintCallable, Category="Loading") void CancelLoading();
	UFUNCTION(BlueprintCallable, Category="Loading") void ReturnToMainMenu();
	UFUNCTION(BlueprintPure, Category="Loading") FASLoadingStatus GetStatus() const { return Status; }
	/** True while preparing in the loading level and while the screen is kept up waiting for the match to start. */
	UFUNCTION(BlueprintPure, Category="Loading") bool IsLoading() const { return bActive || bAwaitingMatchStart; }
	/** Register your preparation tasks synchronously here, then launch your own async loads. */
	UPROPERTY(BlueprintAssignable, Category="Loading") FASLoadingStarted OnLoadingStarted;
	UPROPERTY(BlueprintAssignable, Category="Loading") FASLoadingStatusChanged OnStatusChanged;
	UPROPERTY(BlueprintAssignable, Category="Loading") FASLoadingCompleted OnLoadingCompleted;
	UPROPERTY(BlueprintAssignable, Category="Loading") FASLoadingFailed OnLoadingFailed;
	void AbortForTravelFailure();
	static FString NormalizeMapName(const FString& MapName);
	bool IsLoadingLevelMap(const FString& MapName) const;
	bool IsAwaitingDestination(const UWorld& World) const;
	FGuid GetPreparationId() const { return PreparationId; }
	void BeginLoadingLevelPreparation(const FString& DestinationMap, FGuid TravelId, float RetryIntervalSeconds, bool bHasBoardingScene);
	void FinishBoardingPresentation();
	void ReportLoadingLevelFailure(const FText& Error);
	const FString& GetPendingDestination() const { return PendingDestination; }
	FGuid GetPendingTravelId() const { return PendingTravelId; }
	int32 GetExpectedPlayers() const { return ExpectedPlayers; }
	EASLoadingMemberStage GetLocalStage() const { return LocalStage; }
	uint8 GetLocalProgress() const { return LocalProgress; }
	const TArray<FASLoadingMember>& GetExpectedParty() const { return ExpectedParty; }
	const TArray<TObjectPtr<const UASCharacterDefinition>>& GetPendingBoardingParty() const { return PendingBoardingParty; }
	const TArray<const UMassEntityConfigAsset*>* GetPreparedMassConfigs(const UWorld& World) const;
	TSharedPtr<FASMonsterPreloadRequest> GetPreparedMonsterPreload(const UWorld& World) const;
private:
	friend class FASLoadingRetryTest;
	bool StartLoadingLevelTravel(const FString& DestinationMap, bool bIsMatchTravel);
	void BeginLoading(FText Title, float RetryIntervalSeconds, bool bWaitForPSO);
	struct FTask { FText Label; TWeakObjectPtr<UObject> Owner; };
	TMap<FGuid, FTask> Tasks;
	TArray<FGuid> TaskOrder;
	FASLoadingStatus Status;
	EASLoadingMemberStage LocalStage = EASLoadingMemberStage::Entering;
	uint8 LocalProgress = 0;
	int32 CompletedTasks = 0;
	int32 PeakPendingPSOs = 0;
	TArray<FASLoadingMember> ExpectedParty;
	TArray<FASLoadingMember> LoadingParty;
	FTSTicker::FDelegateHandle TickHandle;
	double StartedAt = 0;
	double ReadySince = 0;
	float PreloadRetryInterval = 120.f;
	double NextPreloadRetryAt = 0;
	bool bActive = false;
	bool bWaitForPSO = true;
	bool bPreparingInLoadingLevel = false;
	bool bPreparationReported = false;
	bool bBoardingPresentationPending = false;
	FString PreparationDestination;
	FGuid PreparationId;
	FString PendingDestination;
	FGuid PendingTravelId;
	int32 ExpectedPlayers = 0;
	UPROPERTY(Transient) TArray<TObjectPtr<const UASCharacterDefinition>> PendingBoardingParty;
	void HandleWorldChanged(UGameInstance* Instance, UWorld* OldWorld, UWorld* NewWorld);
	void HandleSeamlessTravelStart(UWorld* World, const FString& MapName);
	bool Tick(float DeltaSeconds);
	void Fail(const FText& Error);
	void Publish();
	void UpdatePreparationStatus();
	void UpdateLocalProgress(double Now);

	// Destination read-ahead: the map and its always-loaded sublevels are loaded asynchronously as one
	// preparation task, so the disk read happens before the "all players ready" barrier.
	void BeginDestinationPreload();
	void QueueMapPackage(const FString& PackagePath, bool bPersistentMap);
	void HandleMapPackagePreloaded(const FName& PackageName, UPackage* Package, EAsyncLoadingResult::Type Result,
		int32 Generation, bool bPersistentMap, FString PackagePath);
	void FinishDestinationPreload();
	void ReleaseDestinationPreload();
	void RetryFailedPreloads(double Now);
	FGuid PreloadTask;
	int32 PreloadGeneration = 0;
	int32 PendingPreloads = 0;
	int32 ReadAheadSublevels = INDEX_NONE;
	float PersistentMapProgress = 0.0f;
	double NextMapProgressPollAt = 0.0;
	int32 PreloadWorldChangesLeft = 0;
	double PreloadStartedAt = 0;
	double ReleaseReadAheadAt = 0;
	FString PreloadedDestination;
	/** Keeps the read-ahead worlds alive across the transition world's garbage collection. */
	TArray<TStrongObjectPtr<UWorld>> PreloadedMapObjects;
	TMap<FString, bool> FailedReadAheadPackages;

	void CollectDestinationPSOComponents();
	void UpdateDestinationPSOs(double Now);
	void ReleaseDestinationPSOComponents();
	TArray<TWeakObjectPtr<UPrimitiveComponent>> DestinationPSOComponents;
	int32 DestinationPSOTotal = 0;
	double NextDestinationPSOCheckAt = 0;

	/** The main menu reads the private lobby ahead and keeps it resident through the loading level. */
	void TickFrontendReadAhead(double Now);
	void QueueFrontendReadAheadPackage(const FString& PackagePath);
	void HandleFrontendReadAheadPackage(const FName& PackageName, UPackage* Package, EAsyncLoadingResult::Type Result,
		int32 Generation, bool bPersistentMap);
	void ReleaseFrontendReadAhead(const TCHAR* Reason);
	TArray<TStrongObjectPtr<UWorld>> FrontendLobbyWorlds;
	FString FrontendLobbyMap;
	int32 FrontendReadAheadGeneration = 0;
	int32 FrontendReadAheadPending = 0;
	double MenuReadyAt = 0;
	double FrontendReadAheadStartedAt = 0;
	bool bFrontendReadAheadStarted = false;

	void TickLobbyPreparation(double Now);
	bool HasLobbyPreparationTimedOut(double Now) const;
	double LobbyArrivedAt = 0;
	bool bLobbySkillTimeoutLogged = false;

	void StartGrenadePreload();
	/** Keeps grenade dependencies resident across seamless travel and throughout the match. */
	FASItemAssetRequest GrenadePreload;
	void StartAmmoImpactPreload();
	void ReleaseAmmoImpactPreload();
	FASItemAssetRequest AmmoCatalogPreload;
	FASItemAssetRequest AmmoImpactPreload;

	// The same task barrier gates monster assets, but their handles outlive the map read-ahead.
	void StartMonsterPreload();
	void HandleMonsterPreloadFinished(const FString& FailedAsset, FGuid TravelId);
	void ReleaseMonsterPreload();
	FGuid MonsterPreloadTask;
	FString MonsterPreloadDestination;
	TSharedPtr<FASMonsterPreloadRequest> MonsterPreload;
	TWeakObjectPtr<UWorld> PreparedMonsterWorld;
	int32 MonsterPreloadWorldChangesLeft = 0;
	bool bMonsterDestination = false;
	bool bMonsterPreloadFailed = false;

	// Screen kept up in the destination until the server starts the match.
	void TickAwaitMatchStart(double Now);
	void EndAwaitMatchStart(const TCHAR* Reason);
	bool bAwaitingMatchStart = false;
	FString AwaitDestination;
	double AwaitStartedAt = 0;
	double MatchStartSeenAt = 0;
	double RenderWaitStartedAt = 0;
	double PersonalLobbyArrivedAt = 0;
	bool bAssetCompileWaitWarned = false;
};
