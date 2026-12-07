#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"
#include "GameFramework/Actor.h"
#include "ASMonsterSlowFieldProjectile.generated.h"

class AASMonsterSlowFieldActor;
class USceneComponent;

USTRUCT()
struct FASMonsterSlowFieldFlight
{
	GENERATED_BODY()

	UPROPERTY()
	FVector LaunchLocation = FVector::ZeroVector;

	UPROPERTY()
	FVector LandingLocation = FVector::ZeroVector;

	UPROPERTY()
	double StartServerTime = 0.0;

	UPROPERTY()
	float Duration = 0.0f;

	UPROPERTY()
	float ArcHeight = 0.0f;
};

/**
 * 둔화 장판 투척의 서버 권한 포물선 투사체.
 * 실제 충돌 위치가 아니라 Ability가 확정한 예측 착탄점으로 이동하므로 네트워크마다 동일한 장판이 생성된다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API AASMonsterSlowFieldProjectile : public AActor
{
	GENERATED_BODY()

public:
	AASMonsterSlowFieldProjectile();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Deferred Spawn의 FinishSpawning 전에 서버가 호출한다. */
	void InitializeProjectile(const FVector& InImpactLocation, float InTravelDuration, float InArcHeight,
		const FGameplayEffectSpecHandle& InSlowEffectSpec, AActor* InInstigatorAvatar,
		TSubclassOf<AASMonsterSlowFieldActor> InSlowFieldClass, float InFieldRadius, float InFieldDuration);

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "Enemy|SlowField")
	void BP_OnProjectileImpact();

private:
	UFUNCTION(NetMulticast, Reliable)
	void MulticastProjectileImpact(FVector_NetQuantize Location);

	void UpdateFlight();
	void ArriveAtImpact();
	void PlayImpactFeedback(const FVector& Location);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(Replicated)
	FASMonsterSlowFieldFlight Flight;

	TOptional<FVector_NetQuantize> PendingImpactLocation;
	double LocalStartTime = 0.0;
	bool bArrived = false;
	bool bImpactFeedbackPlayed = false;

	FGameplayEffectSpecHandle SlowEffectSpec;
	TWeakObjectPtr<AActor> InstigatorAvatar;
	TSubclassOf<AASMonsterSlowFieldActor> SlowFieldClass;
	float FieldRadius = 280.0f;
	float FieldDuration = 5.0f;
};
