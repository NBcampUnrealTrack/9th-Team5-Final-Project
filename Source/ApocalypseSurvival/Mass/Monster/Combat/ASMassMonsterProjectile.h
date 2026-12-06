#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "GameFramework/Actor.h"
#include "MassCommonTypes.h"
#include "ASMassMonsterProjectile.generated.h"

class UProjectileMovementComponent;
class USphereComponent;
class UGameplayEffect;
class UNiagaraComponent;
class UNiagaraSystem;
struct FASMassMonsterRangedConfigFragment;

USTRUCT()
struct FASMassMonsterProjectileFlight
{
	GENERATED_BODY()

	UPROPERTY()
	FVector Origin = FVector::ZeroVector;

	UPROPERTY()
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY()
	double ServerStartTime = 0.0;

	UPROPERTY()
	float Duration = 0.0f;
};

USTRUCT()
struct FASMassMonsterProjectileVisual
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UNiagaraSystem> System;

	UPROPERTY()
	float Scale = 1.0f;

	UPROPERTY()
	FMassNetworkID Shooter;

	UPROPERTY()
	float AttackStartTime = 0.0f;

	UPROPERTY()
	float ChargeEndTime = 0.0f;

	UPROPERTY()
	uint8 AttackSequence = 0;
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
	void InitializeRangedPattern(const FASMassMonsterRangedConfigFragment& Pattern, UNiagaraComponent* ChargeVFX,
		FMassNetworkID Shooter, uint8 AttackSequence, float AttackStartTime);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USphereComponent> CollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UProjectileMovementComponent> ProjectileMovement;

private:
	UFUNCTION()
	void OnRep_FlightVisual();

	UFUNCTION()
	void HandleOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex, bool bFromSweep,
		const FHitResult& SweepResult);

	UFUNCTION()
	void HandleStop(const FHitResult& ImpactResult);

	void UpdateClientFlight();
	bool TryHitTarget(AActor* Target, const FVector& HitLocation);
	void EndProjectile();

	float Damage = 0.0f;

	UPROPERTY(Replicated)
	FASMassMonsterProjectileFlight Flight;

	UPROPERTY(ReplicatedUsing = OnRep_FlightVisual)
	FASMassMonsterProjectileVisual FlightVisual;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> TransferredChargeVFX;

	UPROPERTY()
	TSubclassOf<UGameplayEffect> OnHitStatusEffect;

	FVector SourceLocation = FVector::ZeroVector;
	FASCombatImpactContext ImpactContext;
	double ClientFlightStartTime = 0.0;
	float FlightTime = 1.0f;
	bool bProjectileInitialized = false;
	bool bFlightVisualStarted = false;
	bool bEnded = false;
	FTimerHandle RangeTimerHandle;
};
