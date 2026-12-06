#include "Core/Rendering/ASDroppedItemOutlineSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/Loot/ASLootOutlineDefinition.h"
#include "Items/Loot/ASLootSettings.h"
#include "Materials/MaterialInterface.h"

namespace
{
	// 1 and 2 are reserved for character silhouettes. Match M_DroppedItemOutline.
	constexpr int32 DroppedItemStencil = 3;
}

void UASDroppedItemOutlineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Outline = GetDefault<UASLootSettings>()->OutlineDefinition.LoadSynchronous();
}

bool UASDroppedItemOutlineSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld() && !IsRunningDedicatedServer();
}

void UASDroppedItemOutlineSubsystem::RegisterMesh(UStaticMeshComponent& Mesh)
{
	if (Outline && Outline->Material && GetWorld()->GetNetMode() != NM_DedicatedServer)
	{
		Mesh.SetCustomDepthStencilValue(DroppedItemStencil);
		LootMeshes.Add(&Mesh);
		RefreshCountdown = 0.0f;
	}
}

void UASDroppedItemOutlineSubsystem::UnregisterMesh(UStaticMeshComponent& Mesh)
{
	if (LootMeshes.Remove(&Mesh) > 0)
	{
		Mesh.SetRenderCustomDepth(false);
		RefreshCountdown = 0.0f;
	}
}

void UASDroppedItemOutlineSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	if (!Outline || !Outline->Material || !World->HasBegunPlay() || World->bIsTearingDown)
	{
		return;
	}
	if (LootMeshes.IsEmpty())
	{
		if (IsValid(OutlineVolume))
		{
			OutlineVolume->bEnabled = false;
		}
		return;
	}
	RefreshCountdown -= DeltaTime;
	if (RefreshCountdown > 0.0f)
	{
		return;
	}
	RefreshCountdown = FMath::Max(0.01f, Outline->RefreshInterval);

	const UGameInstance* GameInstance = World->GetGameInstance();
	const APlayerController* Controller = GameInstance ? GameInstance->GetFirstLocalPlayerController(World) : nullptr;
	const AActor* ViewTarget = Controller ? Controller->GetViewTarget() : nullptr;
	const AASPlayerCameraManager* Camera = Controller ? Cast<AASPlayerCameraManager>(Controller->PlayerCameraManager) : nullptr;
	const FVector Focus = Camera ? Camera->GetFocusLocation() : (ViewTarget ? ViewTarget->GetActorLocation() : FVector::ZeroVector);
	bool bAnyOutlined = false;
	for (auto It = LootMeshes.CreateIterator(); It; ++It)
	{
		UStaticMeshComponent* Mesh = It->Get();
		if (!IsValid(Mesh))
		{
			It.RemoveCurrent();
			continue;
		}
		const bool bInRange = ViewTarget && Mesh->IsVisible() && Mesh->GetStaticMesh()
			&& FVector::DistSquared2D(Mesh->GetComponentLocation(), Focus) <= FMath::Square(FMath::Max(0.f, Outline->Range));
		const AASLootChest* Chest = bInRange ? Cast<AASLootChest>(Mesh->GetOwner()) : nullptr;
		const bool bOutline = bInRange && (!Chest || !Chest->IsOpened() || Chest->HasRemainingLoot());
		if (Mesh->bRenderCustomDepth != bOutline)
		{
			Mesh->SetRenderCustomDepth(bOutline);
		}
		bAnyOutlined |= bOutline;
	}

	if (bAnyOutlined && !IsValid(OutlineVolume))
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		OutlineVolume = World->SpawnActor<APostProcessVolume>(SpawnParams);
		if (OutlineVolume)
		{
			OutlineVolume->bUnbound = true;
			OutlineVolume->Settings.AddBlendable(Outline->Material, 1.0f);
		}
	}
	if (IsValid(OutlineVolume))
	{
		OutlineVolume->bEnabled = bAnyOutlined;
	}
}

TStatId UASDroppedItemOutlineSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASDroppedItemOutlineSubsystem, STATGROUP_Tickables);
}
