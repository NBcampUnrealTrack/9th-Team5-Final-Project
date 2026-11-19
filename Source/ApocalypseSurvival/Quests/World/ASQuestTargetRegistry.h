#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASQuestTargetRegistry.generated.h"

class AASQuestArea;
class AASLootChest;
class AASQuestMonsterSpawner;
class ULevel;

/** One target index per world, shared by every player's personal marker resolver. */
UCLASS()
class APOCALYPSESURVIVAL_API UASQuestTargetRegistry : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	void EnsureInitialized();
	void NotifyTargetsChanged();
	FSimpleMulticastDelegate OnTargetsChanged;
	const TArray<TWeakObjectPtr<AASQuestArea>>& GetAreas() const { return Areas; }
	const TArray<TWeakObjectPtr<AASLootChest>>& GetChests() const { return Chests; }
	const TArray<TWeakObjectPtr<AASQuestMonsterSpawner>>& GetSpawners() const { return Spawners; }
private:
	void RegisterActor(AActor* Actor);
	void UnregisterActor(AActor* Actor);
	void HandleLevelAdded(ULevel* Level, UWorld* World);
	void HandleLevelRemoved(ULevel* Level, UWorld* World);
	void PublishChanges();
	UFUNCTION() void HandleChestInventoryChanged();
	TArray<TWeakObjectPtr<AASQuestArea>> Areas;
	TArray<TWeakObjectPtr<AASLootChest>> Chests;
	TArray<TWeakObjectPtr<AASQuestMonsterSpawner>> Spawners;
	FDelegateHandle SpawnHandle;
	FDelegateHandle DestroyHandle;
	FTimerHandle ChangeTimer;
	bool bInitialized = false;
};
