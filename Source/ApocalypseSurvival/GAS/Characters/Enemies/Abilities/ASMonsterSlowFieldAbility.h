#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASMonsterSlowFieldAbility.generated.h"

class AASMonsterAttackIndicatorActor;
class AASMonsterSlowFieldActor;
class AASMonsterSlowFieldProjectile;
class UAnimMontage;
class UGameplayEffect;

/** SlowField 실행 수치와 에셋 참조를 PatternSet이 소유하기 위한 공용 설정이다. */
USTRUCT(BlueprintType)
struct FASMonsterSlowFieldPatternConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Presentation")
	TObjectPtr<UAnimMontage> Montage;

	/** 비어 있으면 Ability 기본 발사점을 사용한다. 소켓 또는 애니메이션 본 이름이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Presentation")
	FName ProjectileSocketName = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Presentation")
	TSubclassOf<AASMonsterSlowFieldProjectile> ProjectileClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Presentation")
	TSubclassOf<AASMonsterSlowFieldActor> SlowFieldClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Presentation")
	TSubclassOf<AASMonsterAttackIndicatorActor> LandingIndicatorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Effect")
	TSubclassOf<UGameplayEffect> SlowEffectClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float WindupTime = 0.6f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Timing", meta = (ClampMin = "0.0", Units = "s"))
	float RecoveryTime = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Targeting", meta = (ClampMin = "0.0", Units = "s"))
	float PredictionLeadTime = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Targeting", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxThrowDistance = 900.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Projectile", meta = (ClampMin = "0.05", Units = "s"))
	float ProjectileTravelDuration = 0.65f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Projectile", meta = (ClampMin = "0.0", Units = "cm"))
	float ProjectileArcHeight = 240.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Field", meta = (ClampMin = "1.0", Units = "cm"))
	float FieldRadius = 240.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "SlowField|Field", meta = (ClampMin = "0.05", Units = "s"))
	float FieldDuration = 4.0f;
};

/** 플레이어 이동 경로를 예측해 둔화 장판을 투척하는 엘리트 B 전용 패턴. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterSlowFieldAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	UASMonsterSlowFieldAbility();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility, bool bWasCancelled) override;

protected:
	/** 거미처럼 복부에서 발사하는 종의 기본 본/소켓. PatternSet에서 재정의할 수 있다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField")
	FName ProjectileSocketName = NAME_None;

	virtual void BeginPatternWindup() override;
	virtual bool ExecutePatternEffect() override;
	virtual void EndPattern(bool bWasCancelled) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField")
	TSubclassOf<AASMonsterSlowFieldProjectile> ProjectileClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField")
	TSubclassOf<AASMonsterSlowFieldActor> SlowFieldClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField")
	TSubclassOf<AASMonsterAttackIndicatorActor> LandingIndicatorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField")
	TSubclassOf<UGameplayEffect> SlowEffectClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "0.0", Units = "s"))
	float PredictionLeadTime = 0.55f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxThrowDistance = 1700.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "0.05", Units = "s"))
	float ProjectileTravelDuration = 0.65f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "0.0", Units = "cm"))
	float ProjectileArcHeight = 280.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "1.0", Units = "cm"))
	float FieldRadius = 280.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|SlowField", meta = (ClampMin = "0.05", Units = "s"))
	float FieldDuration = 5.0f;

private:
	bool ApplyPatternConfigFromCurrentSpec();
	bool LockTargetAndPredictLandingLocation();
	FVector ClampLandingLocationToThrowRange(const FVector& CandidateLocation) const;
	void SpawnLandingIndicator();
	void DestroyLandingIndicator();
	void FinishRecovery();

	TWeakObjectPtr<AActor> LockedTarget;
	FVector LandingLocation = FVector::ZeroVector;
	bool bHasLandingLocation = false;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> LandingIndicator;
	float ActiveRecoveryDuration = 0.0f;
	bool bUsesPatternConfig = false;
	FName ActiveProjectileSocketName = NAME_None;
	FTimerHandle RecoveryTimerHandle;
};
