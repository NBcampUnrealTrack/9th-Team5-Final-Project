#include "Mass/Monster/Traits/ASMassMonsterVisualizationTrait.h"

#include "Animation/AnimSequence.h"
#include "AnimToTextureDataAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Presentation/ASMassMonsterISMComponent.h"
#include "Mass/Monster/Processors/ASMassMonsterVisualizationProcessors.h"
#include "MassActorSubsystem.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#include "MassLODFragments.h"
#include "MassRepresentationActorManagement.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterVisualizationTrait)

namespace
{
	bool IsMeasuredBoundsValid(const FVector& Min, const FVector& Max)
	{
		return !Min.ContainsNaN() && !Max.ContainsNaN() && Max.X > Min.X && Max.Y > Min.Y && Max.Z > Min.Z;
	}

	void UseStaticMeshRepresentation(FMassRepresentationParameters& Parameters)
	{
		Parameters.LODRepresentation[EMassLOD::High] = EMassRepresentationType::StaticMeshInstance;
		Parameters.LODRepresentation[EMassLOD::Medium] = EMassRepresentationType::StaticMeshInstance;
		Parameters.LODRepresentation[EMassLOD::Low] = EMassRepresentationType::StaticMeshInstance;
		Parameters.LODRepresentation[EMassLOD::Off] = EMassRepresentationType::None;
		Parameters.bKeepLowResActors = false;
		Parameters.bKeepActorExtraFrame = false;
		Parameters.bWaitForActorVisualReadiness = false;
		Parameters.bForceActorRepresentationForExternalActors = false;
		// The engine requires its base management class even when no template Actor is registered.
		Parameters.RepresentationActorManagementClass = UMassRepresentationActorManagement::StaticClass();
	}
}

UASMassMonsterVisualizationTrait::UASMassMonsterVisualizationTrait()
{
	// Visualization LOD Processor와 동일한 필터를 사용해야 Viewer 정보가 전달된다.
	LODParams.FilterTag = FASMassMonsterTag::StaticStruct();
	UseStaticMeshRepresentation(Params);

	LODParams.BaseLODDistance[EMassLOD::High] = 0.0f;
	LODParams.BaseLODDistance[EMassLOD::Medium] = 700.0f;
	LODParams.BaseLODDistance[EMassLOD::Low] = 6000.0f;
	LODParams.BaseLODDistance[EMassLOD::Off] = 15000.0f;

	LODParams.VisibleLODDistance[EMassLOD::High] = 0.0f;
	LODParams.VisibleLODDistance[EMassLOD::Medium] = 900.0f;
	LODParams.VisibleLODDistance[EMassLOD::Low] = 8000.0f;
	LODParams.VisibleLODDistance[EMassLOD::Off] = 15000.0f;
	LODParams.BufferHysteresisOnDistancePercentage = 20.0f;

	LODParams.LODMaxCount[EMassLOD::High] = 64;
	LODParams.LODMaxCount[EMassLOD::Medium] = 300;
	LODParams.LODMaxCount[EMassLOD::Low] = 1000;
	LODParams.LODMaxCount[EMassLOD::Off] = 0;
}

void UASMassMonsterVisualizationTrait::BuildTemplate(
	FMassEntityTemplateBuildContext& BuildContext,
	const UWorld& World) const
{
	// Movement on a dedicated server still needs the same footprint and fall time as the VAT clients.
	if (const UAnimSequence* Death = SkeletalPresentation.DeathAnimation)
	{
		FASMassMonsterProneTraversalConfigFragment Traversal;
		Traversal.FallDuration = Death->GetPlayLength();
		Traversal.ClearanceHeight = SkeletalPresentation.ProneClearanceHeight;
		const UAnimToTextureDataAsset* VAT = SkeletalPresentation.VertexAnimation;
		const UStaticMesh* Mesh = VAT ? VAT->GetStaticMesh() : nullptr;
		FTransform Local = SkeletalPresentation.MeshRelativeTransform;
		FBox FallbackBounds(ForceInit);
		if (Mesh && StaticMeshInstanceDesc.Meshes.Num() == 1 && StaticMeshInstanceDesc.Meshes[0].Mesh == Mesh)
		{
			const int32 DeathIndex = SkeletalPresentation.GetVATAnimationIndex(EASMassMonsterVATClip::Death);
			if (VAT->SampleRate > 0.0f && VAT->Animations.IsValidIndex(DeathIndex))
			{
				const auto& Frames = VAT->Animations[DeathIndex];
				Traversal.FallDuration = (Frames.EndFrame - Frames.StartFrame) / VAT->SampleRate;
			}
			Local = StaticMeshInstanceDesc.Meshes[0].LocalTransform;
			if (StaticMeshInstanceDesc.bUseTransformOffset)
			{
				Local = Local * StaticMeshInstanceDesc.TransformOffset;
			}
			Local.SetScale3D(SkeletalPresentation.MeshRelativeTransform.GetScale3D());
			// The position atlas stores vertex deltas, so include the original mesh geometry as well.
			const FBox MeshBounds = Mesh->GetBoundingBox();
			const FVector DeltaMin(VAT->VertexMinBBox);
			const FVector DeltaMax = DeltaMin + FVector(VAT->VertexSizeBBox);
			FallbackBounds = FBox(MeshBounds.Min + Mesh->GetNegativeBoundsExtension() + DeltaMin,
				MeshBounds.Max - Mesh->GetPositiveBoundsExtension() + DeltaMax).TransformBy(Local);
		}
		FBox Prone = FallbackBounds;
		FBox GetUp = FallbackBounds;
		if (VAT)
		{
			const FSoftObjectPath VATAsset(VAT);
			const FASMassVATTraversalBounds* Measured = GetDefault<UASMassCrowdSettings>()->VATTraversalBounds.FindByPredicate(
				[&VATAsset](const FASMassVATTraversalBounds& Entry) { return Entry.VATAsset == VATAsset; });
			if (Measured)
			{
				if (IsMeasuredBoundsValid(Measured->ProneMin, Measured->ProneMax))
				{
					Prone = FBox(Measured->ProneMin, Measured->ProneMax).TransformBy(Local);
					if (Traversal.ClearanceHeight <= 0.0f)
					{
						Traversal.ClearanceHeight = FMath::Max(0.0f, static_cast<float>(Prone.Max.Z));
					}
				}
				if (IsMeasuredBoundsValid(Measured->GetUpMin, Measured->GetUpMax))
				{
					GetUp = FBox(Measured->GetUpMin, Measured->GetUpMax).TransformBy(Local);
				}
			}
		}
		Traversal.FootprintMin = FVector2D(Prone.Min);
		Traversal.FootprintMax = FVector2D(Prone.Max);
		Traversal.GetUpFootprintMin = FVector2D(GetUp.Min);
		Traversal.GetUpFootprintMax = FVector2D(GetUp.Max);
		FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
		BuildContext.AddConstSharedFragment(Manager.GetOrCreateConstSharedFragment(Traversal));
	}

	if (!bAllowServerSideVisualization && World.IsNetMode(NM_DedicatedServer)
		&& !BuildContext.IsInspectingData())
	{
		return;
	}

	FStaticMeshInstanceVisualizationDesc RuntimeISMDesc = StaticMeshInstanceDesc;
	for (FMassStaticMeshInstanceVisualizationMeshDesc& MeshDesc : RuntimeISMDesc.Meshes)
	{
		MeshDesc.SetSignificanceRange(EMassLOD::High, EMassLOD::Off);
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
			Presentation.bUseExtendedVATCustomData = true;
			BuildContext.AddFragment<FASMassMonsterVATPlaybackFragment>();
			if (!BuildContext.IsInspectingData())
			{
				FMassStaticMeshInstanceVisualizationMeshDesc& MeshDesc = RuntimeISMDesc.Meshes[0];
				const int32 MaterialCount = FMath::Max(MeshDesc.MaterialOverrides.Num(), MeshDesc.Mesh->GetStaticMaterials().Num());
				MeshDesc.MaterialOverrides.SetNum(MaterialCount);
				const FName HitFlashColorParameter(TEXT("HitFlashColor"));
				UObject* MaterialOuter = World.GetSubsystemBase(RepresentationSubsystemClass);
				for (int32 Index = 0; Index < MaterialCount; ++Index)
				{
					UMaterialInterface* Material = MeshDesc.MaterialOverrides[Index];
					if (!Material)
					{
						Material = MeshDesc.Mesh->GetMaterial(Index);
					}
					if (Material)
					{
						if (UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Material, MaterialOuter))
						{
							Instance->SetVectorParameterValue(HitFlashColorParameter, Presentation.HitFlashColor);
							MeshDesc.MaterialOverrides[Index] = Instance;
						}
					}
				}
			}
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("[MassMonsterVisual] VAT and presentation meshes or animation clips do not match: %s."), *GetPathName());
		}
	}

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	BuildContext.AddConstSharedFragment(EntityManager.GetOrCreateConstSharedFragment(Presentation));

	// The engine representation query requires the fragment even with no Actor template.
	BuildContext.AddFragment<FMassActorFragment>();
	BuildContext.AddFragment<FMassViewerInfoFragment>();
	BuildContext.AddFragment<FASMassMonsterProneTraversalPresentationFragment>();
	BuildContext.AddTag<FMassCollectLODViewerInfoTag>();

	FMassRepresentationParameters RuntimeParameters = Params;
	UseStaticMeshRepresentation(RuntimeParameters);
	bool bHasActorSettings = HighResTemplateActor || LowResTemplateActor || Params.bForceActorRepresentationForExternalActors;
	for (const EMassRepresentationType Representation : Params.LODRepresentation)
	{
		bHasActorSettings |= Representation == EMassRepresentationType::HighResSpawnedActor
			|| Representation == EMassRepresentationType::LowResSpawnedActor;
	}
	if (bHasActorSettings && !bWarnedAboutActorRepresentation && !BuildContext.IsInspectingData())
	{
		UE_LOG(LogTemp, Warning, TEXT("[MassMonsterVisual] Ignoring Actor representation settings for %s."), *GetPathName());
		bWarnedAboutActorRepresentation = true;
	}

	// The engine reads these members while registering the descriptor and representation parameters.
	auto& MutableTrait = const_cast<UASMassMonsterVisualizationTrait&>(*this);
	const TGuardValue<FMassRepresentationParameters> ParametersGuard(MutableTrait.Params, RuntimeParameters);
	const TGuardValue<TSubclassOf<AActor>> HighActorGuard(MutableTrait.HighResTemplateActor, TSubclassOf<AActor>());
	const TGuardValue<TSubclassOf<AActor>> LowActorGuard(MutableTrait.LowResTemplateActor, TSubclassOf<AActor>());
	const TGuardValue<FStaticMeshInstanceVisualizationDesc> ISMDescGuard(StaticMeshInstanceDesc, RuntimeISMDesc);
	Super::BuildTemplate(BuildContext, World);
	BuildContext.RequireTag<FASMassMonsterTag>();
}
