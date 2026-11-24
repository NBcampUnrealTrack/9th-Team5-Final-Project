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
	/** 돌진에 맞은 플레이어가 그로기(행동불가)로 서 있는 시간. 이 안에 어퍼컷이 들어가는 연계기라 어퍼컷 타이밍보다 길어야 한다. 0이면 그로기 없이 바로 쓰러진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "s")) float GroggyDuration = 2.0f;
	/** 어퍼컷에 맞은 플레이어가 쓰러져 있는 시간(초). 0이면 플레이어 설정값. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "s")) float PlayerReactionDuration = 0.0f;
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
