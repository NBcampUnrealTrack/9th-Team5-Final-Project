#pragma once

#include "CoreMinimal.h"
#include "Skills/Projectile/ASSkillProjectileActor.h"
#include "ASMonsterPoisonProjectile.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class AASMonsterPoisonChargeActor;

USTRUCT()
struct FASPoisonProjectileVisual
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY()
	float Radius = 0.0f;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ImpactSystem;

	UPROPERTY()
	float ImpactScale = 1.0f;

	UPROPERTY()
	bool bUsesChargePresentation = false;
};

/**
 * 독액 직선 투사체의 공용 Native 표현이다.
 * 독거미와 보스가 같은 비행/충돌 표현을 공유하고, 피해 수치는 Ability의 PatternConfig가 결정한다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASMonsterPoisonProjectile : public AASSkillProjectileActor
{
	GENERATED_BODY()

public:
	AASMonsterPoisonProjectile();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** PatternSet이 소유한 비행 및 충돌 표현을 Deferred Spawn 중 주입한다. */
	void InitializePoisonPresentation(UNiagaraSystem* InTrailSystem,
		UNiagaraSystem* InImpactSystem, float InCollisionRadius, float InImpactScale,
		UStaticMesh* InMesh, UMaterialInterface* InMaterial, bool bUsesChargePresentation = false);
	void AdoptChargePresentation(AASMonsterPoisonChargeActor& Charge);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AS|Monster|Poison Projectile")
	TObjectPtr<UNiagaraComponent> PoisonTrail;

private:
	UFUNCTION()
	void OnRep_ProjectileVisual();

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ProjectileMeshComponent;

	UPROPERTY(ReplicatedUsing = OnRep_ProjectileVisual)
	FASPoisonProjectileVisual ProjectileVisual;

	TWeakObjectPtr<AASMonsterPoisonChargeActor> ReleasedCharge;
};
