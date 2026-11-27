#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"

#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Components/DecalComponent.h"
#include "Core/Rendering/ASIndicatorBuildingDepthSubsystem.h"
#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"
#include "Engine/HitResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialShared.h"
#include "Math/RotationMatrix.h"
#include "SceneInterface.h"
#include "ShaderCore.h"

UASMonsterTelegraphMeshComponent::UASMonsterTelegraphMeshComponent()
{
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCanEverAffectNavigation(false);
	SetCastShadow(false);
	SetReceivesDecals(false);
	SetRenderInDepthPass(false);
	SetVisibility(false);
}

UMaterialInstanceDynamic* UASMonsterTelegraphMeshComponent::SetTelegraphMaterial(UMaterialInterface* SourceMaterial)
{
	SetVisibility(false);
	const UASMonsterAttackIndicatorSettings* Settings = GetDefault<UASMonsterAttackIndicatorSettings>();
	const UMaterial* BaseMaterial = SourceMaterial ? SourceMaterial->GetMaterial() : nullptr;
	const FASMonsterTelegraphMaterialPair* Pair = Settings->OverlayMaterials.FindByPredicate(
		[BaseMaterial](const FASMonsterTelegraphMaterialPair& Entry)
		{
			return BaseMaterial && Entry.SourceMaterial.Get() == BaseMaterial;
		});
	UMaterialInterface* Overlay = Pair ? Pair->OverlayMaterial.LoadSynchronous() : nullptr;
	UStaticMesh* Mesh = Overlay ? Settings->OverlayMesh.LoadSynchronous() : nullptr;
	const FVector Extent = Mesh ? Mesh->GetBounds().BoxExtent : FVector::ZeroVector;
	if (Extent.X <= UE_KINDA_SMALL_NUMBER || Extent.Y <= UE_KINDA_SMALL_NUMBER)
	{
		SetMaterial(0, nullptr);
		return nullptr;
	}

	SetStaticMesh(Mesh);
	SetTranslucentSortPriority(Settings->OverlaySortPriority);
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Overlay, this);
	MID->CopyMaterialUniformParameters(SourceMaterial);
	UASOcclusionSilhouetteSubsystem::SetIndicatorOcclusionParameters(*MID);
	if (UASIndicatorBuildingDepthSubsystem* BuildingDepth = UWorld::GetSubsystem<UASIndicatorBuildingDepthSubsystem>(GetWorld()))
	{
		BuildingDepth->BindIndicator(*this, *MID);
	}
	SetMaterial(0, MID);
	return MID;
}

void UASMonsterTelegraphMeshComponent::AlignToGround(const UDecalComponent& Decal, const FHitResult& Ground)
{
	// Decal UVs map local Z to U and local Y to V. The overlay mesh maps X to U and Y to V.
	const FTransform& DecalTransform = Decal.GetComponentTransform();
	const FVector Forward = DecalTransform.GetUnitAxis(EAxis::Z).GetSafeNormal2D();
	const FVector Normal = Ground.ImpactNormal;
	const FQuat Rotation = FRotationMatrix::MakeFromXZ(
		FVector(Forward.X, Forward.Y, -FVector::DotProduct(Forward, Normal) / Normal.Z), Normal).ToQuat();
	const FVector DecalExtent = Decal.DecalSize * DecalTransform.GetScale3D().GetAbs();
	const FBoxSphereBounds MeshBounds = GetStaticMesh()->GetBounds();
	const FVector Scale(
		DecalExtent.Z / (MeshBounds.BoxExtent.X * Rotation.GetAxisX().Size2D()),
		DecalExtent.Y / (MeshBounds.BoxExtent.Y * Rotation.GetAxisY().Size2D()),
		1.0);
	const float GroundOffset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	const FVector MeshCenter = Ground.ImpactPoint + Normal * GroundOffset;
	SetWorldTransform(FTransform(Rotation, MeshCenter - Rotation.RotateVector(MeshBounds.Origin * Scale), Scale));
}

bool UASMonsterTelegraphMeshComponent::IsTelegraphMaterialReady() const
{
	UMaterialInterface* Material = GetMaterial(0);
	const UWorld* World = GetWorld();
	const FSceneInterface* Scene = World ? World->Scene : nullptr;
	FMaterialResource* Resource = Material && Scene
		? Material->GetMaterialResource(Scene->GetShaderPlatform())
		: nullptr;
	if (!Resource)
	{
		return false;
	}
	if (Resource->IsGameThreadShaderMapComplete())
	{
		return true;
	}
#if WITH_EDITOR
	Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal);
#endif
	return false;
}
