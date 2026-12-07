#pragma once

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "MassRepresentationFragments.h"
#include "MassRepresentationSubsystem.h"
#include "MassRepresentationTypes.h"

namespace ASMassMonsterTesting
{
	struct FISMSample
	{
		const UInstancedStaticMeshComponent* Component = nullptr;
		UMaterialInterface* ConfiguredMaterial = nullptr;
		FTransform InstanceTransform;
		FTransform TransformOffset;
		TConstArrayView<float> CustomData;
		int32 Count = 0;
		int32 InstanceId = INDEX_NONE;
	};

	inline FISMSample SampleISM(UMassRepresentationSubsystem& Subsystem, const FMassEntityHandle Entity,
		const FMassRepresentationFragment& Representation)
	{
		FISMSample Sample;
		if (!Representation.StaticMeshDescHandle.IsValid())
		{
			return Sample;
		}
		auto MeshInfos = Subsystem.GetMutableInstancedStaticMeshInfos();
		const int32 DescriptionIndex = Representation.StaticMeshDescHandle.ToIndex();
		if (!MeshInfos.IsValidIndex(DescriptionIndex))
		{
			return Sample;
		}
		FMassInstancedStaticMeshInfo& MeshInfo = MeshInfos[DescriptionIndex];
		// Check the common visible range even for Off entities, so a stale ISM registers as a failure.
		const auto* Range = MeshInfo.GetLODSignificanceRange(static_cast<float>(EMassLOD::High));
		if (!Range || !Range->ISMCSharedDataPtr)
		{
			return Sample;
		}
		Sample.TransformOffset = MeshInfo.ShouldUseTransformOffset() ? MeshInfo.GetTransformOffset() : FTransform::Identity;
		TArray<FISMCSharedDataKey, TInlineAllocator<1>> Instances;
		for (const FISMCSharedDataKey Key : Range->StaticMeshRefs)
		{
			auto* Shared = Range->ISMCSharedDataPtr->Find(Key);
			auto* ISM = Shared ? Shared->GetMutableISMComponent() : nullptr;
			const auto* Id = Shared ? Shared->GetEntityPrimitiveToIdMap().Find(Entity) : nullptr;
			if (!ISM || !Id || !ISM->IsValidId(*Id) || Instances.Contains(Key))
			{
				continue;
			}
			Instances.Add(Key);
			++Sample.Count;
			if (Sample.Component)
			{
				continue;
			}
			const int32 Index = ISM->GetInstanceIndexForId(*Id);
			Sample.Component = ISM;
			Sample.InstanceId = Id->GetAsIndex();
			ISM->GetInstanceTransform(Index, Sample.InstanceTransform, true);
			for (const auto& MeshDesc : MeshInfo.GetDesc().Meshes)
			{
				if (MeshDesc.Mesh && MeshDesc.Mesh == ISM->GetStaticMesh())
				{
					Sample.ConfiguredMaterial = MeshDesc.MaterialOverrides.IsValidIndex(0) && MeshDesc.MaterialOverrides[0]
						? MeshDesc.MaterialOverrides[0].Get() : MeshDesc.Mesh->GetMaterial(0);
					break;
				}
			}
			const int32 Stride = ISM->NumCustomDataFloats;
			const int32 Offset = Index * Stride;
			if (Stride > 0 && ISM->PerInstanceSMCustomData.IsValidIndex(Offset + Stride - 1))
			{
				Sample.CustomData = MakeArrayView(&ISM->PerInstanceSMCustomData[Offset], Stride);
			}
		}
		return Sample;
	}
}
