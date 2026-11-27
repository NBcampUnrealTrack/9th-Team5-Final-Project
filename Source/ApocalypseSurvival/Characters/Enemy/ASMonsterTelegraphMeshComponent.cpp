#include "Characters/Enemy/ASMonsterTelegraphMeshComponent.h"

#include "Characters/Enemy/Data/ASMonsterAttackIndicatorSettings.h"
#include "Core/Rendering/ASIndicatorBuildingDepthSubsystem.h"
#include "Core/Rendering/ASOcclusionSilhouetteSubsystem.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialShared.h"
#include "SceneInterface.h"
#include "ShaderCore.h"

namespace
{
	constexpr float InteriorOpacityScale = 0.5f;
	const FName InteriorOpacityParameters[] = { FName(TEXT("BaseOpacity")), FName(TEXT("FillOpacity")) };
}

UASMonsterTelegraphMeshComponent::UASMonsterTelegraphMeshComponent()
{
	SetRenderInDepthPass(false);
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
	if (!Overlay)
	{
		SetMaterial(0, nullptr);
		return nullptr;
	}

	SetTranslucentSortPriority(Settings->OverlaySortPriority);
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Overlay, this);
	MID->CopyMaterialUniformParameters(SourceMaterial);
	ApplyInteriorOpacityScale(*MID, *SourceMaterial);
	UASOcclusionSilhouetteSubsystem::SetIndicatorOcclusionParameters(*MID);
	if (UASIndicatorBuildingDepthSubsystem* BuildingDepth = UWorld::GetSubsystem<UASIndicatorBuildingDepthSubsystem>(GetWorld()))
	{
		BuildingDepth->BindIndicator(*this, *MID);
	}
	SetMaterial(0, MID);
	return MID;
}

void UASMonsterTelegraphMeshComponent::ApplyInteriorOpacityScale(UMaterialInstanceDynamic& Overlay,
	const UMaterialInterface& Source)
{
	for (const FName Parameter : InteriorOpacityParameters)
	{
		float SourceOpacity = 0.0f;
		if (Source.GetScalarParameterValue(FHashedMaterialParameterInfo(Parameter), SourceOpacity))
		{
			Overlay.SetScalarParameterValue(Parameter, SourceOpacity * InteriorOpacityScale);
		}
	}
}

void UASMonsterTelegraphMeshComponent::ApplyOutlineParameters(UMaterialInstanceDynamic& Overlay,
	const float ReferenceExtent)
{
	if (ReferenceExtent <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const UASMonsterAttackIndicatorSettings* Settings = GetDefault<UASMonsterAttackIndicatorSettings>();
	const float BorderWidth = Settings->OverlayBorderWidth / ReferenceExtent;
	Overlay.SetScalarParameterValue(TEXT("OutlineWidth"), BorderWidth);
	Overlay.SetScalarParameterValue(TEXT("InnerOutlineWidth"), BorderWidth);
	Overlay.SetScalarParameterValue(TEXT("EdgeSoftness"), Settings->OverlayEdgeSoftness / ReferenceExtent);
}

bool UASMonsterTelegraphMeshComponent::UpdateGroundProjection(const UDecalComponent& Decal, const FVector& Center,
	const float TraceStartHeight, const float TraceDepth)
{
	const double GroundOffset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	return ProjectGround(Decal, Center, GroundOffset, TraceStartHeight, TraceDepth);
}

bool UASMonsterTelegraphMeshComponent::UpdateGroundProjection(const FVector& Center, const FVector& HalfForward,
	const FVector& HalfRight, const float TraceStartHeight, const float TraceDepth)
{
	const double GroundOffset = GetDefault<UASMonsterAttackIndicatorSettings>()->OverlayGroundOffset;
	return ProjectGround(Center, HalfForward, HalfRight, GroundOffset, TraceStartHeight, TraceDepth);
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
