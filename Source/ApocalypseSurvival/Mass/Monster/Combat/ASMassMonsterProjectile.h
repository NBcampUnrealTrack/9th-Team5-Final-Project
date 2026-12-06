#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "GameFramework/Actor.h"
#include "ASMassMonsterProjectile.generated.h"

class UProjectileMovementComponent;
class USphereComponent;
class UGameplayEffect;
class UNiagaraComponent;
class UNiagaraSystem;
struct FASMassMonsterRangedConfigFragment;

USTRUCT()
struct FASMassMonsterProjectileVisual
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY()
	float Scale = 1.0f;

	/** 공이 사라질 때(부딪힘, 맞힘, 사거리 끝) 그 자리에 한 번 터지는 작은 독 튐. */
	UPROPERTY()
	TObjectPtr<UNiagaraSystem> ImpactSystem;

	UPROPERTY()
	float ImpactScale = 1.0f;
};

/** ASC를 갖지 않는 Mass 원거리 몬스터가 발사하는 서버 권위 직선 투사체. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASMassMonsterProjectile : public AActor
{
	GENERATED_BODY()

public:
	AASMassMonsterProjectile();

	void InitializeProjectile(float InDamage, const FVector& InSourceLocation,
		const FVector& Direction, float Speed, float MaxRange,
		const FASCombatImpactContext& InImpactContext = FASCombatImpactContext());
	void InitializeRangedPattern(const FASMassMonsterRangedConfigFragment& Pattern, UNiagaraComponent* ChargeVFX);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

	/** 패턴에 ImpactVFX 가 없을 때 쓰는 독 튐 효과. 크기 = DefaultImpactVFXScale x 패턴의 공 크기. */
	UPROPERTY(EditDefaultsOnly, Category = "VFX")
	TObjectPtr<UNiagaraSystem> DefaultImpactVFX;

	UPROPERTY(EditDefaultsOnly, Category = "VFX", meta = (ClampMin = "0.01"))
	float DefaultImpactVFXScale = 1.15f;

private:
	UFUNCTION()
	void OnRep_FlightVisual();

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleStop(const FHitResult& ImpactResult);

	bool TryHitTarget(AActor* Target, const FVector& HitLocation);
	void EndProjectile();
	void SpawnImpactVisual() const;

	float Damage = 0.0f;
	UPROPERTY(ReplicatedUsing = OnRep_FlightVisual)
	FASMassMonsterProjectileVisual FlightVisual;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> TransferredChargeVFX;

	UPROPERTY()
	TSubclassOf<UGameplayEffect> OnHitStatusEffect;

	FVector SourceLocation = FVector::ZeroVector;
	FASCombatImpactContext ImpactContext;
	float FlightTime = 1.0f;
	bool bEnded = false;
	FTimerHandle RangeTimerHandle;
};
