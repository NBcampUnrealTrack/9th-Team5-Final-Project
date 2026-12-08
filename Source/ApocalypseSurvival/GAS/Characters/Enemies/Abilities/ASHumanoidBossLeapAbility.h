#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "ASHumanoidBossLeapAbility.generated.h"

class UCurveVector;
class UAnimMontage;
class UGameplayEffect;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossLeapConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) uint8 RequiredPhase = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> ChargeBegin;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> ChargeLoop;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UAnimMontage> Attack;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UCurveVector> JumpPath;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSubclassOf<UGameplayEffect> DamageEffect;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinChargeTime = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxChargeTime = 3.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AttackPlayRate = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlightDuration = 50.0f / 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius = 650;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxRadius = 1500;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxJumpDistance = 450;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Damage = 20;
	bool IsValid() const;
	float GetChargeTime(float HealthPercent) const;
	float GetRadiusForHealth(float HealthPercent) const;
};

/** Fixed landing telegraph, charge begin/loop, then a single leap impact. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossLeapAbility : public UASHumanoidBossPatternAbility
{
	GENERATED_BODY()
public:
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* Event) override;
protected:
	virtual void StartWindupPresentation() override;
	virtual bool GetWindupTelegraph(FASHumanoidBossTelegraph& Out) const override;
	virtual bool ExecuteTelegraphedPattern() override;
	virtual void EndPattern(bool bCancelled) override;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "s", ToolTip = "How much earlier than the landing the landing effects (Hit Cues) play. 0 plays them at the landing."))
	float HitCueLeadTime = 0.1f;
private:
	friend class FASHumanoidBossLeapTest;
	bool LoadConfig();
	void StartLoop();
	void Land();
	void PlayLandingCues(const FVector& Origin);
	void PlayEarlyLandingCues();
	void FinishRecovery();
	UPROPERTY(Transient) FASHumanoidBossLeapConfig Config;
	FVector Landing = FVector::ZeroVector;
	FVector Facing = FVector::ForwardVector;
	float ChargedRadius = 300;
	float WindupScale = 1;
	FTimerHandle LoopTimer, LandingTimer, RecoveryTimer, LandingCueTimer;
	bool bLandingCuesPlayed = false;
	TOptional<uint16> MotionId;
	uint8 SavedMovementMode = 0;
	uint8 SavedCustomMode = 0;
	bool bMovementChanged = false;
};
