#pragma once

#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"
#include "Delegates/Delegate.h"
#include "GameplayTagContainer.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"

class AASGameMode;
struct FStreamableHandle;
class UMaterialInterface;
class UMassEntityConfigAsset;
class UNiagaraSystem;
class UMeshComponent;
class UWorld;

/** Discovers the content of one match and retains its async loads until the match leaves the destination. */
class FASMonsterPreloadRequest : public TSharedFromThis<FASMonsterPreloadRequest>
{
public:
	DECLARE_DELEGATE_OneParam(FOnFinished, const FString& /* FailedAsset */);

	~FASMonsterPreloadRequest();
	void Start(const UWorld& Destination, TConstArrayView<UWorld*> Worlds, FOnFinished OnFinished);
	void TickPresentation(const UWorld& World);
	bool IsFinished() const { return PresentationState == EPresentationState::Finished; }
	const TArray<const UMassEntityConfigAsset*>& GetMassConfigs() const { return MassConfigs; }
	int32 GetAssetCount() const { return RequestedPaths.Num(); }
	int32 GetMaterialCount() const { return Materials.Num(); }
	int32 GetNiagaraSystemCount() const { return NiagaraSystems.Num(); }
	bool IsReady() const { return bReady; }
	static const AASGameMode* FindGameModeDefaults(const UWorld& World);

private:
	enum class EPresentationState : uint8
	{
		NotStarted,
		WaitingForShaders,
		WaitingForPSOs,
		Finished
	};

	void QueuePath(const FSoftObjectPath& Path);
	void StartMapAssets(const UWorld& World, const AASGameMode* Mode, TSet<FSoftObjectPath> SpawnRoots);
	void VisitObject(const UObject* Object);
	void VisitProperties(const UStruct& Struct, const void* Data, const UObject& Owner);
	void VisitPresentationReference(const UObject* Object);
	void QueueGameplayCues();
	void QueueRegistryDependencies();
	void LoadPendingPaths();
	void HandleLoaded(int32 BatchId);
	bool UpdatePresentationShaders(const UWorld& World);
	void PrecachePresentationPSOs();
	void Finish(const FString& FailedAsset = {});

	TSet<FObjectKey> VisitedObjects;
	TSet<FSoftObjectPath> RequestedPaths;
	TSet<FSoftObjectPath> OptionalPaths;
	TArray<FSoftObjectPath> PendingPaths;
	TSet<FGameplayTag> CueTags;
	TSet<FGameplayTag> CueRoots;
	TSet<FSoftObjectPath> CuePaths;
	TSet<FSoftObjectPath> RegistryRoots;
	TArray<FSoftObjectPath> InFlightPaths;
	TArray<TWeakObjectPtr<UMaterialInterface>> Materials;
	TArray<TWeakObjectPtr<UNiagaraSystem>> NiagaraSystems;
	TArray<TWeakObjectPtr<UMeshComponent>> MeshComponents;
	FGraphEventArray PresentationPSOEvents;
	TArray<TSharedPtr<FStreamableHandle>> LoadHandles;
	TArray<const UMassEntityConfigAsset*> MassConfigs;
	FOnFinished Completion;
	FString DestinationWorld;
	int32 LastBatchId = 0;
	EPresentationState PresentationState = EPresentationState::NotStarted;
	bool bRegistryDependenciesQueued = false;
	bool bPreparePresentation = true;
	bool bCollectedMeshMaterials = false;
	bool bReady = false;
};
