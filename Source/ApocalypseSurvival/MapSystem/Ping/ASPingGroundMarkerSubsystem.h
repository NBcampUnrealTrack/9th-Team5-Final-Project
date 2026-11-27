#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASPingGroundMarkerSubsystem.generated.h"

class AActor;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** 활성 핑의 지면 링을 표시한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPingGroundMarkerSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

private:
	UStaticMeshComponent* CreateMarker(const FVector& Location, float Radius);
	void DestroyMarkers();

	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UStaticMeshComponent>> Markers;

	UPROPERTY(Transient)
	TObjectPtr<AActor> MarkerOwner;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GroundMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> PlaneMesh;

	bool bTriedLoadingAssets = false;
};
