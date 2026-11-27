#pragma once

#include "Characters/Enemy/ASMonsterGroundFieldMeshComponent.h"
#include "ASMonsterTelegraphMeshComponent.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;

/** Draws a ground telegraph in the final translucency pass. */
UCLASS()
class UASMonsterTelegraphMeshComponent : public UASMonsterGroundFieldMeshComponent
{
	GENERATED_BODY()

public:
	UASMonsterTelegraphMeshComponent();

	UMaterialInstanceDynamic* SetTelegraphMaterial(UMaterialInterface* SourceMaterial);
	static void ApplyInteriorOpacityScale(UMaterialInstanceDynamic& Overlay, const UMaterialInterface& Source);
	static void ApplyOutlineParameters(UMaterialInstanceDynamic& Overlay, float ReferenceExtent);
	bool UpdateGroundProjection(const UDecalComponent& Decal, const FVector& Center,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
	bool UpdateGroundProjection(const FVector& Center, const FVector& HalfForward, const FVector& HalfRight,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
	bool IsTelegraphMaterialReady() const;
};
