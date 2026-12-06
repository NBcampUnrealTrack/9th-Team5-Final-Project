#include "Core/Loading/ASMonsterAssetPreloadSubsystem.h"

#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Loading/ASMonsterAssetPreloadRoots.h"
#include "Core/Loading/ASMonsterPreloadRequest.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Zone/ASMapDefinition.h"

bool UASMonsterAssetPreloadSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

void UASMonsterAssetPreloadSubsystem::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	TryStartFromWorld();
	if (World.GetNetMode() == NM_Client && Request)
	{
		FinishInitialPreload();
	}
}

bool UASMonsterAssetPreloadSubsystem::StartForDefinition(const UASMapDefinition& Definition)
{
	if (Request) return true;
	const UASSpawnDefinition* Spawn = Definition.SpawnDefinition.Get();
	if (!Spawn) return false;

	UWorld& World = *GetWorld();
	const UGameInstance* Instance = World.GetGameInstance();
	if (const UASLoadingFlowSubsystem* Loading = Instance ? Instance->GetSubsystem<UASLoadingFlowSubsystem>() : nullptr;
		Loading)
	{
		TSharedPtr<FASMonsterPreloadRequest> Prepared = Loading->GetPreparedMonsterPreload(World);
		if (Prepared && Prepared->HasZoneAssetPreload())
		{
			Request = MoveTemp(Prepared);
			return true;
		}
	}

	TSet<FSoftObjectPath> SpawnRoots;
	if (!ASMonsterAssetPreloadRoots::GatherWorldSpawnRoots(World, *Spawn, SpawnRoots) || SpawnRoots.IsEmpty()) return false;

	Request = MakeShared<FASMonsterPreloadRequest>();
	Request->StartZoneAssets(World, MoveTemp(SpawnRoots));
	return true;
}

void UASMonsterAssetPreloadSubsystem::TryStartFromWorld()
{
	if (Request) return;
	if (const UASMapDefinition* Definition = ASMonsterAssetPreloadRoots::FindMapDefinition(*GetWorld()))
	{
		StartForDefinition(*Definition);
	}
}

void UASMonsterAssetPreloadSubsystem::FinishInitialPreload()
{
	if (bFinishedInitialPreload) return;
	TryStartFromWorld();
	if (!Request) return;
	bFinishedInitialPreload = true;
	Request->FinishAssetLoadsBeforeGameplay();
}

void UASMonsterAssetPreloadSubsystem::Deinitialize()
{
	Request.Reset();
	Super::Deinitialize();
}
