#include "MapSystem/Vision/ASBuildingCutaway.h"

#include "ApocalypseSurvival.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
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
	if (TriggerArea && !ASMapShapeUtils::HasFlatRotation(TriggerArea))
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Cutaway '%s', component '%s': World Pitch and Roll must be within 0.1 degrees of zero; height-ignoring containment is wrong for tilted shapes."),
			*GetName(), *TriggerArea->GetName());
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
	if (bNewCut)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& Part : UpperParts)
		{
			if (UPrimitiveComponent* Component = Part.Get(); Component && Component->IsVisible())
			{
				HiddenParts.Add(Component);
				Component->SetVisibility(false, false);
			}
		}
	}
	else
	{
		// 숨김 책임이 있는 부품만 복원하거나 넘긴다.
		for (const TWeakObjectPtr<UPrimitiveComponent>& Part : HiddenParts)
		{
			if (UPrimitiveComponent* Component = Part.Get())
			{
				bool bHandedOver = false;
				for (TActorIterator<AASBuildingCutaway> It(GetWorld()); It; ++It)
				{
					if (It->bCut && It->UpperParts.Contains(Part))
					{
						// 다른 영역에 남아 있으면 복원 책임을 넘긴다.
						It->HiddenParts.AddUnique(Part);
						bHandedOver = true;
						break;
					}
				}
				if (!bHandedOver)
				{
					Component->SetVisibility(true, false);
				}
			}
		}
		HiddenParts.Reset();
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
		// 관전 중이면 카메라가 따라가는 팀원을 기준으로 한다.
		const APawn* ViewPawn = Cast<APawn>(Controller->GetViewTarget());
		const APawn* Pawn = ViewPawn ? ViewPawn : Controller->GetPawn();
		if (Pawn && ASMapShapeUtils::ShapeContainsLocation(TriggerArea, Pawn->GetActorLocation(), true))
		{
			return true;
		}
	}
	return false;
}
