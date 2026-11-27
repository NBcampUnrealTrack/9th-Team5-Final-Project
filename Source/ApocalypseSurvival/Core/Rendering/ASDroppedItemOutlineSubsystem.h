#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASDroppedItemOutlineSubsystem.generated.h"

class APostProcessVolume;
class UMaterialInterface;
class UStaticMeshComponent;

/** Manages the local post-process outline for visible dropped item meshes. */
UCLASS()
class UASDroppedItemOutlineSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	UASDroppedItemOutlineSubsystem();
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void RegisterMesh(UStaticMeshComponent& Mesh);
	void UnregisterMesh(UStaticMeshComponent& Mesh);

private:
	UPROPERTY()
	TObjectPtr<UMaterialInterface> OutlineMaterial;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> OutlineVolume;

	TSet<TWeakObjectPtr<UStaticMeshComponent>> DroppedMeshes;
	float RefreshCountdown = 0.0f;
};
