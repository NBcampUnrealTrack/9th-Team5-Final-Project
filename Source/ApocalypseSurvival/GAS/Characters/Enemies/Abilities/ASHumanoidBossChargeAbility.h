#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderChargeAbility.h"
#include "ASHumanoidBossChargeAbility.generated.h"

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossChargeConfig : public FASBossSpiderChargeConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) uint8 RequiredPhase = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> WindupMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> ActionMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> UppercutMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> MissRecoveryMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutPlayRate = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutHitFraction = 0.45f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutRadius = 200;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutAngle = 360;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutDamage = 30;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UppercutLaunchSpeed = 600;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MissRecoveryTime = 0.3f;
	/** Giant footstep dust Cue during the charge. Empty plays nothing; the Spider's Cues are no longer inherited. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Categories = "GameplayCue")) FGameplayTag MoveCueTag;
	/** Giant Cue when the charge stops. Empty plays nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (Categories = "GameplayCue")) FGameplayTag StopCueTag;
	bool IsValid() const;
};

/** Uses the Spider's actual charge executor; only the giant presentation/follow-up differs. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossChargeAbility : public UASBossSpiderChargeAbility
{
	GENERATED_BODY()
public:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicate, bool bCancelled) override;
protected:
	virtual bool ResolveChargeConfig(FASBossSpiderChargeConfig& Out) const override;
	virtual AActor* ResolveChargeTarget() const override;
	virtual void StartWindupPresentation() override;
	virtual void StartActionPresentation() override;
	virtual void StartRecoveryPresentation() override;
	virtual void OnChargeContact(AActor* Target) override;
	virtual void ApplyChargeDamage(const FASBossSpiderChargeConfig& ChargeConfig, AASMonsterCharacter& Monster) override {}
	virtual bool MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& End) override;
	virtual float GetChargeRecoveryDuration() const override;
	virtual void ApplyLockedFacing() override;
	virtual FGameplayTag GetChargeMoveCueTag() const override { return Config.MoveCueTag; }
	virtual FGameplayTag GetChargeStopCueTag() const override { return Config.StopCueTag; }
private:
	friend class FASHumanoidBossChargeTest;
	bool LoadConfig();
	void HitUppercut();
	UPROPERTY(Transient) FASHumanoidBossChargeConfig Config;
	TWeakObjectPtr<AActor> RequestedTarget;
	TWeakObjectPtr<AActor> ContactTarget;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> UppercutIndicator;
	FVector ChargeFacing = FVector::ForwardVector;
	FVector UppercutOrigin = FVector::ZeroVector, UppercutFacing = FVector::ForwardVector;
	bool bUppercutStarted = false;
	float WindupScale = 1;
	FTimerHandle UppercutTimer;
};
