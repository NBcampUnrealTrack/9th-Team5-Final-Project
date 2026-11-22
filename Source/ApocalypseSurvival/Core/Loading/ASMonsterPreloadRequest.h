#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "GameplayTagContainer.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/SoftObjectPath.h"

class AASGameMode;
struct FStreamableHandle;
class UMassEntityConfigAsset;
class UWorld;

/** Discovers the content of one match and retains its async loads until the match leaves the destination. */
class FASMonsterPreloadRequest : public TSharedFromThis<FASMonsterPreloadRequest>
{
public:
	DECLARE_DELEGATE_OneParam(FOnFinished, const FString& /* FailedAsset */);

	~FASMonsterPreloadRequest();
	void Start(const UWorld& Destination, TConstArrayView<UWorld*> Worlds, FOnFinished OnFinished);
	const TArray<const UMassEntityConfigAsset*>& GetMassConfigs() const { return MassConfigs; }
	int32 GetAssetCount() const { return RequestedPaths.Num(); }
	bool IsReady() const { return bReady; }
	static const AASGameMode* FindGameModeDefaults(const UWorld& World);

private:
	void QueuePath(const FSoftObjectPath& Path);
	void VisitObject(const UObject* Object);
	void VisitProperties(const UStruct& Struct, const void* Data, const UObject& Owner);
	void QueueGameplayCues();
	void LoadPendingPaths();
	void HandleLoaded(TArray<FSoftObjectPath> Paths);
	void Finish(const FString& FailedAsset = {});

	TSet<FObjectKey> VisitedObjects;
	TSet<FSoftObjectPath> RequestedPaths;
	TArray<FSoftObjectPath> PendingPaths;
	TSet<FGameplayTag> CueTags;
	TSet<FGameplayTag> CueRoots;
	TArray<TSharedPtr<FStreamableHandle>> LoadHandles;
	TArray<const UMassEntityConfigAsset*> MassConfigs;
	FOnFinished Completion;
	bool bReady = false;
};
