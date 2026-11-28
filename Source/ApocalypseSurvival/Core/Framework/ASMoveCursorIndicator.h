#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASMoveCursorIndicator.generated.h"

class UDynamicMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UNiagaraSystem;

/** Short-lived world-space feedback for a local player's accepted move command. */
UCLASS(Transient, NotBlueprintable)
class AASMoveCursorIndicator final : public AActor
{
	GENERATED_BODY()

public:
	AASMoveCursorIndicator();

	static void Spawn(AActor& Owner, const FVector& Destination, UNiagaraSystem* RingFX);
	virtual void Tick(float DeltaSeconds) override;

private:
	static constexpr int32 ArrowCount = 4;

	void Initialize(UNiagaraSystem* RingFX);
	void UpdatePresentation();

	UPROPERTY()
	TObjectPtr<UDynamicMeshComponent> Ring;

	UPROPERTY()
	TArray<TObjectPtr<UDynamicMeshComponent>> Arrows;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SolidMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ArrowMaterial;

	float Age = 0.0f;
};
