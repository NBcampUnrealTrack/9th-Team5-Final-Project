#include "Characters/Enemy/ASMonsterPoisonProjectile.h"
#include "Characters/Enemy/ASMonsterPoisonChargeActor.h"

#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

AASMonsterPoisonProjectile::AASMonsterPoisonProjectile()
{
	PoisonTrail = CreateDefaultSubobject<UNiagaraComponent>(TEXT("PoisonTrail"));
	PoisonTrail->SetupAttachment(RootComponent);
	PoisonTrail->SetAutoActivate(false);

	ProjectileMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ProjectileMesh"));
	ProjectileMeshComponent->SetupAttachment(RootComponent);
	ProjectileMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMeshComponent->SetGenerateOverlapEvents(false);
	ProjectileMeshComponent->SetCanEverAffectNavigation(false);
	ProjectileMeshComponent->SetCastShadow(false);
}

void AASMonsterPoisonProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AASMonsterPoisonProjectile, ProjectileVisual, COND_InitialOnly);
}

void AASMonsterPoisonProjectile::InitializePoisonPresentation(UNiagaraSystem* InTrailSystem,
	UNiagaraSystem* InImpactSystem, const float InCollisionRadius, const float InImpactScale,
	UStaticMesh* InMesh, UMaterialInterface* InMaterial, const bool bUsesChargePresentation)
{
	if (CollisionComponent)
	{
		CollisionComponent->SetSphereRadius(FMath::Max(1.0f, InCollisionRadius));
	}

	ImpactFX = InImpactSystem;
	ImpactFXScale = FMath::Max(0.01f, InImpactScale);

	ProjectileVisual.Mesh = InMesh;
	ProjectileVisual.Material = InMaterial;
	ProjectileVisual.Radius = FMath::Max(1.0f, InCollisionRadius) * 0.75f;
	ProjectileVisual.System = InTrailSystem;
	ProjectileVisual.ImpactSystem = InImpactSystem;
	ProjectileVisual.ImpactScale = InImpactScale;
	ProjectileVisual.bUsesChargePresentation = bUsesChargePresentation;
	OnRep_ProjectileVisual();
}

void AASMonsterPoisonProjectile::AdoptChargePresentation(AASMonsterPoisonChargeActor& Charge)
{
	ReleasedCharge = &Charge;
	Charge.ReleaseToProjectile(*this);
}

void AASMonsterPoisonProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HasAuthority())
	{
		if (AASMonsterPoisonChargeActor* Charge = ReleasedCharge.Get())
		{
			Charge->Destroy();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void AASMonsterPoisonProjectile::BeginPlay()
{
	Super::BeginPlay();
	OnRep_ProjectileVisual();
}

void AASMonsterPoisonProjectile::OnRep_ProjectileVisual()
{
	ImpactFX = ProjectileVisual.ImpactSystem;
	ImpactFXScale = FMath::Max(0.01f, ProjectileVisual.ImpactScale);
	if (GetNetMode() != NM_DedicatedServer && PoisonTrail && !ProjectileVisual.bUsesChargePresentation)
	{
		if (PoisonTrail->GetAsset() != ProjectileVisual.System)
		{
			PoisonTrail->SetAsset(ProjectileVisual.System);
		}
		if (ProjectileVisual.System && PoisonTrail->IsRegistered() && !PoisonTrail->IsActive())
		{
			PoisonTrail->Activate(true);
		}
	}
	UStaticMesh* Mesh = ProjectileVisual.Mesh.Get();
	ProjectileMeshComponent->SetStaticMesh(Mesh);
	if (Mesh)
	{
		const double MeshRadius = FMath::Max(1.0, Mesh->GetBounds().BoxExtent.GetMax());
		ProjectileMeshComponent->SetRelativeScale3D(FVector(ProjectileVisual.Radius / MeshRadius));
		ProjectileMeshComponent->SetMaterial(0, ProjectileVisual.Material.Get());
	}
}
