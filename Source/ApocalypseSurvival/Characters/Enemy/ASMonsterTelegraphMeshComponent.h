#pragma once

#include "Components/DynamicMeshComponent.h"
#include "ASMonsterTelegraphMeshComponent.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;

/** Draws a ground telegraph in the final translucency pass. */
UCLASS()
class UASMonsterTelegraphMeshComponent : public UDynamicMeshComponent
{
	GENERATED_BODY()

public:
	UASMonsterTelegraphMeshComponent();

	UMaterialInstanceDynamic* SetTelegraphMaterial(UMaterialInterface* SourceMaterial);
	bool UpdateGroundProjection(const UDecalComponent& Decal, const FVector& Center,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
	bool UpdateGroundProjection(const FVector& Center, const FVector& HalfForward, const FVector& HalfRight,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
	bool IsTelegraphMaterialReady() const;

private:
	FVector ProjectedCenter = FVector::ZeroVector;
	FVector ProjectedHalfForward = FVector::ZeroVector;
	FVector ProjectedHalfRight = FVector::ZeroVector;
	TMap<TWeakObjectPtr<UPrimitiveComponent>, FTransform> ProjectedSurfaces;
	double NextGroundRefreshTime = 0.0;
	bool bHasGroundTriangles = false;
};
