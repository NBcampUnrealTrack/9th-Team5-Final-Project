#include "Quests/World/ASQuestTargetRegistry.h"
#include "Quests/World/ASQuestArea.h"
#include "Quests/World/ASQuestMonsterSpawner.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"

bool UASQuestTargetRegistry::ShouldCreateSubsystem(UObject* Outer) const
{
	const auto* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld();
}

void UASQuestTargetRegistry::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SpawnHandle = GetWorld()->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &ThisClass::RegisterActor));
	DestroyHandle = GetWorld()->AddOnActorDestroyedHandler(FOnActorDestroyed::FDelegate::CreateUObject(this, &ThisClass::UnregisterActor));
	FWorldDelegates::LevelAddedToWorld.AddUObject(this, &ThisClass::HandleLevelAdded);
	FWorldDelegates::LevelRemovedFromWorld.AddUObject(this, &ThisClass::HandleLevelRemoved);
}

void UASQuestTargetRegistry::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	EnsureInitialized();
}

void UASQuestTargetRegistry::EnsureInitialized()
{
	if (bInitialized) return;
	bInitialized = true;
	// Loaded actors need one seed pass; subsequent changes arrive through world/streaming events.
	for (TActorIterator<AActor> It(GetWorld()); It; ++It) RegisterActor(*It);
}

void UASQuestTargetRegistry::RegisterActor(AActor* Actor)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld()) return;
	if (auto* Area = Cast<AASQuestArea>(Actor)) Areas.AddUnique(Area);
	else if (auto* Spawner = Cast<AASQuestMonsterSpawner>(Actor)) Spawners.AddUnique(Spawner);
	else if (auto* Chest = Cast<AASLootChest>(Actor))
	{
		Chests.AddUnique(Chest);
		if (auto* Inventory = Chest->GetLootInventory())
			Inventory->OnInventoryChanged.AddUniqueDynamic(this, &ThisClass::HandleChestInventoryChanged);
	}
	else return;
	NotifyTargetsChanged();
}

void UASQuestTargetRegistry::UnregisterActor(AActor* Actor)
{
	int32 Removed = 0;
	if (auto* Area = Cast<AASQuestArea>(Actor)) Removed = Areas.Remove(Area);
	else if (auto* Spawner = Cast<AASQuestMonsterSpawner>(Actor)) Removed = Spawners.Remove(Spawner);
	else if (auto* Chest = Cast<AASLootChest>(Actor))
	{
		Removed = Chests.Remove(Chest);
		if (auto* Inventory = Chest->GetLootInventory())
			Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleChestInventoryChanged);
	}
	if (Removed) NotifyTargetsChanged();
}

void UASQuestTargetRegistry::HandleLevelAdded(ULevel* Level, UWorld* World)
{
	if (World != GetWorld() || !Level) return;
	for (AActor* Actor : Level->Actors) RegisterActor(Actor);
}

void UASQuestTargetRegistry::HandleLevelRemoved(ULevel* Level, UWorld* World)
{
	if (World != GetWorld()) return;
	if (Level) for (AActor* Actor : Level->Actors) UnregisterActor(Actor);
}

void UASQuestTargetRegistry::HandleChestInventoryChanged() { NotifyTargetsChanged(); }

void UASQuestTargetRegistry::NotifyTargetsChanged()
{
	if (!GetWorld() || GetWorld()->bIsTearingDown || ChangeTimer.IsValid()) return;
	// Actor spawning and initial loot construction can emit multiple changes in the same frame.
	ChangeTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::PublishChanges);
}

void UASQuestTargetRegistry::PublishChanges()
{
	ChangeTimer.Invalidate();
	OnTargetsChanged.Broadcast();
}

void UASQuestTargetRegistry::Deinitialize()
{
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	FWorldDelegates::LevelRemovedFromWorld.RemoveAll(this);
	if (auto* World = GetWorld())
	{
		World->RemoveOnActorSpawnedHandler(SpawnHandle);
		World->RemoveOnActorDestroyedHandler(DestroyHandle);
		World->GetTimerManager().ClearTimer(ChangeTimer);
	}
	for (const auto& Chest : Chests)
		if (Chest.IsValid())
			if (auto* Inventory = Chest->GetLootInventory())
				Inventory->OnInventoryChanged.RemoveDynamic(this, &ThisClass::HandleChestInventoryChanged);
	OnTargetsChanged.Clear();
	Areas.Reset(); Chests.Reset(); Spawners.Reset();
	Super::Deinitialize();
}
