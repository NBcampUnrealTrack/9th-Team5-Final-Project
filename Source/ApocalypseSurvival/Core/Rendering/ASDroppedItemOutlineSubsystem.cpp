#include "Core/Rendering/ASDroppedItemOutlineSubsystem.h"

#include "Components/StaticMeshComponent.h"
#include "Core/Framework/ASPlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Items/Loot/ASLootChest.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// 1 and 2 are reserved for character silhouettes. Match M_DroppedItemOutline.
	constexpr int32 DroppedItemStencil = 3;
	constexpr float RefreshInterval = 0.1f;
	constexpr double OutlineRange = 2000.0; // cm from the camera's ground focus
}

UASDroppedItemOutlineSubsystem::UASDroppedItemOutlineSubsystem()
{
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
		TEXT("/Game/ApocalypseSurvival/Art/PostProcess/M_DroppedItemOutline.M_DroppedItemOutline"));
	OutlineMaterial = Material.Object;
}

bool UASDroppedItemOutlineSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld() && !IsRunningDedicatedServer();
}

void UASDroppedItemOutlineSubsystem::RegisterMesh(UStaticMeshComponent& Mesh)
{
	if (OutlineMaterial && GetWorld()->GetNetMode() != NM_DedicatedServer)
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
	if (!World->HasBegunPlay() || World->bIsTearingDown)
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
	RefreshCountdown = RefreshInterval;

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
			&& FVector::DistSquared2D(Mesh->GetComponentLocation(), Focus) <= FMath::Square(OutlineRange);
		const AASLootChest* Chest = bInRange ? Cast<AASLootChest>(Mesh->GetOwner()) : nullptr;
		const bool bOutline = bInRange && (!Chest || Chest->HasRemainingLoot());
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
			OutlineVolume->Settings.AddBlendable(OutlineMaterial, 1.0f);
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
