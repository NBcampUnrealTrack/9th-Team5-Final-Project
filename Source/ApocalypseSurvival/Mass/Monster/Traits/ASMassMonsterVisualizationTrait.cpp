#include "Mass/Monster/Traits/ASMassMonsterVisualizationTrait.h"

#include "AnimToTextureDataAsset.h"
#include "Engine/World.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Presentation/ASMassMonsterISMComponent.h"
#include "Mass/Monster/Presentation/ASMassMonsterRepresentationActorManagement.h"
#include "MassActorSubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#include "MassLODFragments.h"
#include "MassRepresentationFragments.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterVisualizationTrait)

UASMassMonsterVisualizationTrait::UASMassMonsterVisualizationTrait()
{
	// Visualization LOD Processor와 동일한 필터를 사용해야 Viewer 정보가 전달된다.
	LODParams.FilterTag = FASMassMonsterTag::StaticStruct();
	Params.LODRepresentation[EMassLOD::High] = EMassRepresentationType::StaticMeshInstance;
	Params.LODRepresentation[EMassLOD::Medium] = EMassRepresentationType::StaticMeshInstance;
	Params.LODRepresentation[EMassLOD::Low] = EMassRepresentationType::StaticMeshInstance;
	Params.LODRepresentation[EMassLOD::Off] = EMassRepresentationType::None;
	// LowResTemplateActor 없이도 ISM 복귀 프레임에 High Actor를 유지하기 위한 엔진 설정이다.
	Params.bKeepLowResActors = true;
	Params.bKeepActorExtraFrame = true;
	Params.bWaitForActorVisualReadiness = true;
	Params.RepresentationActorManagementClass = UASMassMonsterRepresentationActorManagement::StaticClass();

	LODParams.BaseLODDistance[EMassLOD::High] = 0.0f;
	LODParams.BaseLODDistance[EMassLOD::Medium] = 700.0f;
	LODParams.BaseLODDistance[EMassLOD::Low] = 6000.0f;
	LODParams.BaseLODDistance[EMassLOD::Off] = 15000.0f;

	LODParams.VisibleLODDistance[EMassLOD::High] = 0.0f;
	LODParams.VisibleLODDistance[EMassLOD::Medium] = 900.0f;
	LODParams.VisibleLODDistance[EMassLOD::Low] = 8000.0f;
	LODParams.VisibleLODDistance[EMassLOD::Off] = 15000.0f;
	LODParams.BufferHysteresisOnDistancePercentage = 20.0f;

	// High LOD가 곧 활성 Skeletal Actor 상한이다. 성능 측정 후 플랫폼별로 조정한다.
	LODParams.LODMaxCount[EMassLOD::High] = 64;
	LODParams.LODMaxCount[EMassLOD::Medium] = 300;
	LODParams.LODMaxCount[EMassLOD::Low] = 1000;
	LODParams.LODMaxCount[EMassLOD::Off] = 0;
}

void UASMassMonsterVisualizationTrait::BuildTemplate(
	FMassEntityTemplateBuildContext& BuildContext,
	const UWorld& World) const
{
	if (!bAllowServerSideVisualization && World.IsNetMode(NM_DedicatedServer)
		&& !BuildContext.IsInspectingData())
	{
		return;
	}

	FStaticMeshInstanceVisualizationDesc RuntimeISMDesc = StaticMeshInstanceDesc;
	for (FMassStaticMeshInstanceVisualizationMeshDesc& MeshDesc : RuntimeISMDesc.Meshes)
	{
		if (MeshDesc.ISMComponentClass.Get() == UInstancedStaticMeshComponent::StaticClass())
		{
			MeshDesc.ISMComponentClass = UASMassMonsterISMComponent::StaticClass();
		}
	}

	FASMassMonsterPresentationConfigFragment Presentation = SkeletalPresentation;
	if (const UAnimToTextureDataAsset* VAT = Presentation.VertexAnimation)
	{
		TArray<const UAnimSequence*, TInlineAllocator<8>> Clips;
		for (int32 Index = 0; Index <= static_cast<int32>(EASMassMonsterVATClip::Cast); ++Index)
		{
			const auto Clip = static_cast<EASMassMonsterVATClip>(Index);
			if (const UAnimSequence* Animation = Presentation.GetAnimation(Clip);
				Animation || Clip <= EASMassMonsterVATClip::Death)
			{
				Clips.Add(Animation);
			}
		}
		const bool bMatchingMeshes = Presentation.SkeletalMesh && VAT->GetSkeletalMesh() == Presentation.SkeletalMesh
			&& RuntimeISMDesc.IsValid() && RuntimeISMDesc.Meshes.Num() == 1
			&& RuntimeISMDesc.Meshes[0].Mesh == VAT->GetStaticMesh();
		if (bMatchingMeshes)
		{
			FTransform& VATTransform = RuntimeISMDesc.Meshes[0].LocalTransform;
			if (RuntimeISMDesc.bUseTransformOffset)
			{
				// Mass applies the per-mesh transform before the descriptor offset.
				VATTransform = VATTransform * RuntimeISMDesc.TransformOffset;
				RuntimeISMDesc.bUseTransformOffset = false;
				RuntimeISMDesc.TransformOffset = FTransform::Identity;
			}
			VATTransform.SetScale3D(Presentation.MeshRelativeTransform.GetScale3D());
		}

		if (bMatchingMeshes && VAT->SampleRate > 0.0f && VAT->Animations.Num() == Clips.Num()
			&& VAT->AnimSequences.Num() == Clips.Num())
		{
			for (int32 Index = 0; Index < Clips.Num(); ++Index)
			{
				if (!Clips[Index] || VAT->AnimSequences[Index].AnimSequence.Get() != Clips[Index]
					|| !VAT->AnimSequences[Index].bEnabled)
				{
					Presentation.VertexAnimation = nullptr;
					break;
				}
			}
		}
		else
		{
			Presentation.VertexAnimation = nullptr;
		}

		if (Presentation.VertexAnimation)
		{
			BuildContext.AddFragment<FASMassMonsterVATPlaybackFragment>();
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[MassMonsterVisual] VAT and presentation meshes or animation clips do not match: %s."), *GetPathName());
		}
	}

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(Presentation));

	// 같은 Entity가 원거리 ISM과 근거리 풀링 Actor 사이를 오간다.
	BuildContext.AddFragment<FMassActorFragment>();
	BuildContext.AddFragment<FMassViewerInfoFragment>();
	BuildContext.AddTag<FMassCollectLODViewerInfoTag>();

	// The engine registers the descriptor from this member during template construction.
	const TGuardValue<FStaticMeshInstanceVisualizationDesc> ISMDescGuard(StaticMeshInstanceDesc, RuntimeISMDesc);
	Super::BuildTemplate(BuildContext, World);
	BuildContext.RequireTag<FASMassMonsterTag>();
}
