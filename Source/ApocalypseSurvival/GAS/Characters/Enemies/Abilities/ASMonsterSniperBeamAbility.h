#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASMonsterSniperBeamAbility.generated.h"

class AASMonsterBeamTelegraphActor;
class AASMonsterPoisonChargeActor;
class UNiagaraSystem;
class UAnimMontage;
class UGameplayEffect;

/** 에셋 경로 없이 PatternSet에서 조준 단계, 입 소켓, 애니메이션과 빔 표현을 지정한다. */
USTRUCT(BlueprintType)
struct FASMonsterSniperBeamPatternConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Timing", meta = (ClampMin = "0.05"))
	float TrackingDuration = 0.7f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Timing", meta = (ClampMin = "0.05"))
	float LockDuration = 0.4f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Timing", meta = (ClampMin = "0.0"))
	float ActionDuration = 0.8666667f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Timing", meta = (ClampMin = "0.02"))
	float BeamDisplayDuration = 0.18f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Timing", meta = (ClampMin = "0.0"))
	float RecoveryTime = 0.75f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Range", meta = (ClampMin = "1.0"))
	float BeamLength = 1200.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Range", meta = (ClampMin = "1.0"))
	float BeamWidth = 90.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	FName MuzzleSocketName = TEXT("VFX_Mouth");
	/** 축적 구체가 얼굴을 덮지 않도록 몬스터 정면으로 확보하는 거리(월드 cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation", meta = (ClampMin = "0.0", Units = "cm"))
	float MuzzleForwardClearance = 80.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	TObjectPtr<UAnimMontage> Montage;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	FName WindupSection = TEXT("WindupStart");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	FName ActionSection = TEXT("Action");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	FName RecoverySection = TEXT("Recovery");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	TSubclassOf<AASMonsterBeamTelegraphActor> TelegraphClass;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	TObjectPtr<UNiagaraSystem> ChargeVFX;
	/** 시스템 로컬 Vec3 User.BeamStart/BeamEnd와 float User.BeamWidth를 사용하는 빔 Niagara. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Presentation")
	TObjectPtr<UNiagaraSystem> BeamVFX;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Damage")
	TSubclassOf<UGameplayEffect> DamageEffectClass;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Damage")
	TSubclassOf<UGameplayEffect> OnHitStatusEffectClass;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 0.0f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Beam|Damage", meta = (ClampMin = "0.0"))
	float AttackPowerScale = 2.25f;
};

/** 엘리트 B의 기존 설정과 PatternSet 기반 독거미 고압 독액포가 공유하는 저격 빔 실행기. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterSniperBeamAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	UASMonsterSniperBeamAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam")
	TSubclassOf<AASMonsterBeamTelegraphActor> TelegraphClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "0.05", Units = "s"))
	float TrackingDuration = 1.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "0.05", Units = "s"))
	float LockDuration = 0.35f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "0.02", Units = "s"))
	float TrackingUpdateInterval = 1.0f / 15.0f;

	/** PatternSet 빔의 추적 회전 속도. 기존 Turn 애니메이션의 최대 약 92deg/s에 맞춘다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam",
		meta = (ClampMin = "1.0", Units = "deg/s"))
	float TrackingYawRate = 90.0f;

	/** 목표 각도에 가까워질수록 회전을 완만하게 줄이는 보간 속도다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "0.01"))
	float TrackingInterpSpeed = 8.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "1.0", Units = "cm"))
	float BeamLength = 2200.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (ClampMin = "1.0", Units = "cm"))
	float BeamWidth = 90.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (Units = "cm"))
	float MuzzleForwardOffset = 75.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SniperBeam", meta = (Units = "cm"))
	float MuzzleHeightOffset = 70.0f;

private:
	bool ResolveBeamConfig();
	void BeginRecovery();
	void FinishRecovery();
	void ClearPoisonCharge();
	bool LockTarget();
	void UpdateTrackingAim();
	void LockAim();
	void FireBeam();
	void FinishBeam(bool bWasCancelled);
	void DestroyTelegraph();
	FVector GetMuzzleLocation() const;
	float GetBlockedBeamLength(const FVector& Start, const FVector& Direction) const;
	void RefreshBeamPath();

	TWeakObjectPtr<AActor> LockedTarget;
	TWeakObjectPtr<AASMonsterBeamTelegraphActor> Telegraph;
	TWeakObjectPtr<AASMonsterPoisonChargeActor> PoisonCharge;
	UPROPERTY(Transient)
	FASMonsterSniperBeamPatternConfig ActiveConfig;
	bool bUsePatternConfig = false;
	bool bBeamFired = false;
	FVector LockedDirection = FVector::ForwardVector;
	FVector LockedStartLocation = FVector::ZeroVector;
	float LockedLength = 0.0f;
	double LastTrackingUpdateTime = 0.0;
	bool bAimLocked = false;
	FTimerHandle TrackingTimerHandle;
	FTimerHandle LockTimerHandle;
	FTimerHandle FireTimerHandle;
	FTimerHandle RecoveryTimerHandle;
	bool bSavedOrientToMovement = false;
	bool bSavedControllerDesiredRotation = false;
	bool bSavedControllerYaw = false;
	bool bSavedRotation = false;
};
