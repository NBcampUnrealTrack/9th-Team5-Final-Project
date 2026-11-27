#pragma once

#include "Components/DynamicMeshComponent.h"
#include "ASMonsterGroundFieldMeshComponent.generated.h"

class UDecalComponent;
class UMaterialInterface;

/** Projects visual effect meshes onto the same ground surfaces used by monster attack telegraphs. */
UCLASS()
class UASMonsterGroundFieldMeshComponent : public UDynamicMeshComponent
{
	GENERATED_BODY()

public:
	UASMonsterGroundFieldMeshComponent();

	bool SetGroundFieldMaterial(UMaterialInterface* Material);
	bool UpdateGroundField(const FVector& Center, float Radius);
	bool UpdateGroundField(const UDecalComponent& Decal, const FVector& Center);
	void ClearGroundField();

protected:
	bool ProjectGround(const UDecalComponent& Decal, const FVector& Center, double GroundOffset,
		float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);
	bool ProjectGround(const FVector& Center, const FVector& HalfForward, const FVector& HalfRight,
		double GroundOffset, float TraceStartHeight = 500.0f, float TraceDepth = 3000.0f);

private:
	FVector ProjectedCenter = FVector::ZeroVector;
	FVector ProjectedHalfForward = FVector::ZeroVector;
	FVector ProjectedHalfRight = FVector::ZeroVector;
	TMap<TWeakObjectPtr<UPrimitiveComponent>, FTransform> ProjectedSurfaces;
	double NextGroundRefreshTime = 0.0;
	bool bHasGroundTriangles = false;
};
