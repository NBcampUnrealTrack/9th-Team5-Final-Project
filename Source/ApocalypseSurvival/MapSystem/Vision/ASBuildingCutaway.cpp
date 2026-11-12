#include "MapSystem/Vision/ASBuildingCutaway.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Shared/ASMapShapeUtils.h"

namespace
{
	// 지붕은 천장 높이 바로 아래에 걸쳐 있어서 여유를 둔다.
	constexpr float RoofTolerance = 120.0f;
	// 1층 벽의 처마 장식이 천장 높이를 조금 넘는 것은 위층으로 보지 않는다.
	constexpr float UpperFloorMargin = 150.0f;
}

AASBuildingCutaway::AASBuildingCutaway()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.1f;
	SetReplicates(false);
	SetCanBeDamaged(false);

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	TriggerArea = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerArea"));
	TriggerArea->SetupAttachment(SceneRoot);
	TriggerArea->SetBoxExtent(FVector(500.0, 500.0, 200.0));
	TriggerArea->ShapeColor = FColor(255, 160, 0);
	TriggerArea->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TriggerArea->SetGenerateOverlapEvents(false);
	TriggerArea->SetCanEverAffectNavigation(false);
}

void AASBuildingCutaway::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false);
		return;
	}
	GatherUpperParts();
}

void AASBuildingCutaway::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ApplyCut(false);
	Super::EndPlay(EndPlayReason);
}

void AASBuildingCutaway::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const bool bInside = IsLocalPawnInside();
	if (bInside != bCut)
	{
		ApplyCut(bInside);
	}
}

void AASBuildingCutaway::GatherUpperParts()
{
	UpperParts.Reset();
	const float CutZ = GetActorLocation().Z + CutHeight;
	for (const AActor* Target : TargetActors)
	{
		if (!IsValid(Target))
		{
			continue;
		}
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Target);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!Mesh || !Mesh->IsRegistered() || !Mesh->GetStaticMesh())
			{
				continue;
			}
			if (const UInstancedStaticMeshComponent* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh))
			{
				if (Instanced->GetInstanceCount() == 0)
				{
					continue;
				}
			}
			// 평평한 지붕은 두께가 0 이므로 높이 범위가 0 이어도 건너뛰지 않는다.
			const FBoxSphereBounds MeshBounds = Mesh->Bounds;
			const float MinZ = MeshBounds.Origin.Z - MeshBounds.BoxExtent.Z;
			const float MaxZ = MeshBounds.Origin.Z + MeshBounds.BoxExtent.Z;
			if (MinZ >= CutZ - RoofTolerance || MaxZ > CutZ + UpperFloorMargin)
			{
				UpperParts.Add(Mesh);
			}
		}
	}
}

void AASBuildingCutaway::ApplyCut(const bool bNewCut)
{
	bCut = bNewCut;
	for (const TWeakObjectPtr<UPrimitiveComponent>& Part : UpperParts)
	{
		if (UPrimitiveComponent* Component = Part.Get())
		{
			Component->SetVisibility(!bNewCut, false);
		}
	}
}

bool AASBuildingCutaway::IsLocalPawnInside() const
{
	const UWorld* World = GetWorld();
	if (!World || !TriggerArea)
	{
		return false;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (!Controller || !Controller->IsLocalController())
		{
			continue;
		}
		const APawn* Pawn = Controller->GetPawn();
		if (Pawn && ASMapShapeUtils::ShapeContainsLocation(TriggerArea, Pawn->GetActorLocation(), true))
		{
			return true;
		}
	}
	return false;
}
