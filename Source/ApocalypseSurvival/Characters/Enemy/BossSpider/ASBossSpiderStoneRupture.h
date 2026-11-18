#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ASBossSpiderStoneRupture.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;

/** Short-lived, collision-free presentation. Each client builds the geometry from the same seed. */
UCLASS(Blueprintable)
class AASBossSpiderStoneRupture : public AActor
{
	GENERATED_BODY()

public:
	AASBossSpiderStoneRupture();
	static void Spawn(TSubclassOf<AASBossSpiderStoneRupture> PresentationClass, AActor& Source,
		const FVector& Origin, float RingRadius, float RingWidth, bool bLanding);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, Category = "Stone Rupture|Presentation")
	TObjectPtr<UMaterialInterface> StoneMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Stone Rupture|Presentation")
	TObjectPtr<UNiagaraSystem> DustSystem;

private:
	struct FStone
	{
		UDynamicMeshComponent* Mesh = nullptr; // Owned by this actor as a registered instance component.
		FVector GroundLocation;
		float Travel = 0.0f;
		float Delay = 0.0f;
		float DustScale = 1.0f;
		bool bDustTriggered = false;
	};

	void UpdatePresentation(float Age);
	float GetAge() const;

	UPROPERTY(Replicated)
	float RingRadius = 0.0f;
	UPROPERTY(Replicated)
	float RingWidth = 0.0f;
	UPROPERTY(Replicated)
	float StartServerTime = 0.0f;
	UPROPERTY(Replicated)
	int32 Seed = 0;
	UPROPERTY(Replicated)
	bool bLanding = false;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ActiveMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UDynamicMeshComponent> GroundFissures;

	TArray<FStone> Stones;
};
