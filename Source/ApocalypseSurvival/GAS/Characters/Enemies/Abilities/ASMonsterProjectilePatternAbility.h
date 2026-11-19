#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASMonsterProjectilePatternAbility.generated.h"

class AASSkillProjectileActor;
class ACharacter;
class AASMonsterAttackIndicatorActor;
class AASMonsterPoisonChargeActor;
class UAnimMontage;
class UGameplayEffect;
class UMaterialInterface;
class UNiagaraSystem;
class UStaticMesh;

/** 보스와 엘리트가 공유할 수 있는 단발 직선 투사체 Pattern 설정이다. */
USTRUCT(BlueprintType)
struct FASMonsterProjectilePatternConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	FName SpawnSocketName = TEXT("VFX_Mouth");

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float WindupTime = 0.75f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float RecoveryTime = 0.65f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight")
	TSubclassOf<AASSkillProjectileActor> ProjectileClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TSubclassOf<AASMonsterAttackIndicatorActor> WindupIndicatorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TObjectPtr<UStaticMesh> ProjectileMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TObjectPtr<UMaterialInterface> ProjectileMaterial;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TObjectPtr<UNiagaraSystem> ProjectileVFX;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation")
	TObjectPtr<UNiagaraSystem> ImpactVFX;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation", meta = (ClampMin = "1.0", Units = "cm"))
	float CollisionRadius = 32.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Presentation", meta = (ClampMin = "0.01"))
	float ImpactVFXScale = 1.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight", meta = (ClampMin = "1.0", Units = "cm/s"))
	float ProjectileSpeed = 1200.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight", meta = (ClampMin = "1.0", Units = "cm"))
	float ProjectileRange = 900.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight", meta = (ClampMin = "-1"))
	int32 PierceCount = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight", meta = (Units = "cm"))
	float SpawnForwardOffset = 95.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Flight", meta = (Units = "cm"))
	float SpawnHeightOffset = 55.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage")
	TSubclassOf<UGameplayEffect> OnHitStatusEffectClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage", meta = (ClampMin = "0.0"))
	float AttackPowerScale = 0.85f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Projectile|Damage")
	EASImpactPreset ImpactPreset = EASImpactPreset::Standard;
};

/**
 * PatternSet의 설정을 읽어 목표를 조준하고 실제 직선 투사체를 발사하는 공용 Ability다.
 * 부채꼴 즉발 판정과 달리 투사체가 이동한 경로에서만 명중한다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMonsterProjectilePatternAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

private:
	bool ResolveProjectileConfig(FASMonsterProjectilePatternConfig& OutConfig,
		FASMonsterPatternEntry& OutPattern) const;
	bool IsTargetInActivationRange(const AActor& Monster, const AActor& Target,
		const FASMonsterPatternEntry& Pattern) const;
	void FireProjectile();
	void FinishRecovery();
	void SpawnWindupIndicator(AActor& Monster);
	void ClearWindupIndicator();
	void SpawnPoisonCharge(ACharacter& Monster);
	void ClearPoisonCharge();
	FVector ResolveSpawnLocation(const AActor& Monster, const FVector& Facing) const;
	TArray<FGameplayEffectSpecHandle> MakeProjectileEffectSpecs() const;

	FASMonsterProjectilePatternConfig ActiveConfig;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> WindupIndicator;
	TWeakObjectPtr<AASMonsterPoisonChargeActor> PoisonCharge;
	FVector LockedSpawnLocation = FVector::ZeroVector;
	FVector LockedDirection = FVector::ForwardVector;
	FTimerHandle WindupTimerHandle;
	FTimerHandle RecoveryTimerHandle;
	bool bHasActiveConfig = false;
};
