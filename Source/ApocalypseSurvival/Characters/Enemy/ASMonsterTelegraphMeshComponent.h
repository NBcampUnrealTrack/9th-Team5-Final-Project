#pragma once

#include "Components/StaticMeshComponent.h"
#include "ASMonsterTelegraphMeshComponent.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;

/** Draws a ground telegraph in the final translucency pass. */
UCLASS()
class UASMonsterTelegraphMeshComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	UASMonsterTelegraphMeshComponent();

	UMaterialInstanceDynamic* SetTelegraphMaterial(UMaterialInterface* SourceMaterial);
	void AlignToGround(const UDecalComponent& Decal, const FHitResult& Ground);
	bool IsTelegraphMaterialReady() const;
};
