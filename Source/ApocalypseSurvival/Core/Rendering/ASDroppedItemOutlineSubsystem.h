#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASDroppedItemOutlineSubsystem.generated.h"

class APostProcessVolume;
class UASLootOutlineDefinition;
class UStaticMeshComponent;

/** Manages the local post-process outline for visible world loot. */
UCLASS()
class UASDroppedItemOutlineSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void RegisterMesh(UStaticMeshComponent& Mesh);
	void UnregisterMesh(UStaticMeshComponent& Mesh);

private:
	UPROPERTY(Transient)
	TObjectPtr<UASLootOutlineDefinition> Outline;

	UPROPERTY(Transient)
	TObjectPtr<APostProcessVolume> OutlineVolume;

	TSet<TWeakObjectPtr<UStaticMeshComponent>> LootMeshes;
	float RefreshCountdown = 0.0f;
};
