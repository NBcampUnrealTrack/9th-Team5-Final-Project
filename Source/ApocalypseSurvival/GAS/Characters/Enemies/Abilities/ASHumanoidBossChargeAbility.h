#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderChargeAbility.h"
#include "GAS/Characters/Enemies/Abilities/ASHumanoidBossPatternAbility.h"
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
	/** 켜면 돌진에 맞은 플레이어에게 어퍼컷 피격과 같은 반응(쓰러짐, 그로기 없음, Player Reaction Duration)을 준다. 꺼져 있으면 Impact Preset과 Groggy Duration을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit") bool bContactUsesUppercutReaction = false;
	/** 돌진에 맞은 플레이어를 돌진 방향으로 밀어내는 거리(cm). 0이면 밀어내지 않는다. 약한 넉백용. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "cm")) float ContactKnockbackDistance = 0.0f;
	/** 어퍼컷에 맞은 플레이어가 체공하면서 함께 밀려나는 수평 거리(cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "cm")) float UppercutKnockbackDistance = 140.0f;
	/** 어퍼컷에 맞은 플레이어가 공중에 떠 있는 시간(초). 길수록 오래 체공한다. 기본 0.4는 기존 동작과 같다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.25", Units = "s")) float UppercutHangTime = 0.4f;
	/** 어퍼컷에 맞은 플레이어가 착지한 뒤, 누운 채로 있다가 일어나기 시작하기까지의 시간(초). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "s")) float UppercutLandingLieTime = 0.1f;
	/** 어퍼컷에 맞은 플레이어가 떠오르는 높이(cm). 기본 80은 기존 동작과 같다. 체공 시간을 늘리면 함께 키워야 자연스럽다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "cm")) float UppercutLaunchHeight = 80.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MissRecoveryTime = 0.3f;
	/** 돌진이 지형지물(벽 등)에 부딪혔을 때 보스가 그로기로 멈춰 있는 시간. 0이면 그로기 없이 기존 후딜(Miss Recovery)을 쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact", meta = (ClampMin = "0.0", Units = "s")) float WallStunDuration = 0.0f;
	/** 돌진 중 벽 충돌 검사에만 쓰는 캡슐 반경 배율. 1이면 캡슐이 벽에 닿는 순간 멈추고, 줄이면 벽에 더 붙은 뒤 멈춘다. 너무 줄이면 몸통이 벽에 파고든다. 플레이어 접촉 판정에는 영향이 없다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact", meta = (ClampMin = "0.1", ClampMax = "1.0")) float WallContactRadiusScale = 1.0f;
	/** 벽 기절 뒤 다음 패턴을 점프 공격으로 몰아 줄지. 돌진은 제외되고, 점프 공격을 쓸 수 없는 거리나 쿨타임이면 다른 패턴으로 넘어간다. 기본 꺼짐. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact") bool bLeapAfterWallStun = false;
	/** 기절이 끝난 뒤에도 점프 공격 연계가 유지되는 시간. 이 안에 점프 공격을 못 쓰면 연계는 사라진다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact", meta = (ClampMin = "0.0", Units = "s", EditCondition = "bLeapAfterWallStun")) float LeapFollowUpWindow = 3.0f;
	/** 벽에 부딪혔을 때 재생할 몽타주. 비어 있으면 Miss Recovery Montage를 쓴다. 정지 시간은 Wall Stun Duration이 정한다. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact") TObjectPtr<UAnimMontage> WallStunMontage;
	/** Wall Stun Montage 재생 속도. 0이면 몽타주 길이를 Wall Stun Duration에 맞춰 늘이거나 줄인다(예: 1초 몽타주, 3초 기절 → 0.33배). 기본 1은 원래 속도. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wall Impact", meta = (ClampMin = "0.0")) float WallStunMontagePlayRate = 1.0f;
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
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "GameplayCues played once when this attack begins its windup."))
	TArray<FASHumanoidBossVfxCue> WindupCues;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "GameplayCues played immediately before this attack applies damage."))
	TArray<FASHumanoidBossVfxCue> HitCues;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Categories = "GameplayCue", ToolTip = "Sustained GameplayCue for the weapon swing trail. Empty disables the trail."))
	FGameplayTag SwingTrailCueTag;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "s", ToolTip = "How long before the hit the sword trail starts."))
	float SwingTrailLeadTime = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "s", ToolTip = "How long the sword trail remains active. Zero disables it."))
	float SwingTrailDuration = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Categories = "GameplayCue", ToolTip = "GameplayCue played once when the charge run starts: a streak effect from the start point toward the destination. The cue receives the charge direction, distance (RawMagnitude) and run time (NormalizedMagnitude). Empty disables it."))
	FGameplayTag ChargeTrailCueTag;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Categories = "GameplayCue", ToolTip = "GameplayCue played repeatedly along the charge run, under the boss's feet (small drifting dust). Empty disables it."))
	FGameplayTag ChargeDustCueTag;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "50.0", Units = "cm", ToolTip = "Distance the boss runs between two dust puffs."))
	float ChargeDustSpacing = 150.0f;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "1.0", Units = "cm", ToolTip = "Size of each dust puff, passed to the cue as its magnitude (an attack radius, so smaller means a smaller puff)."))
	float ChargeDustMagnitude = 180.0f;
	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", Units = "cm", ToolTip = "How far behind the boss each dust puff is placed."))
	float ChargePuffRearOffset = 100.0f;
	void PlayVfxCues(const TArray<FASHumanoidBossVfxCue>& Cues, const FVector& BaseLocation, const FVector& Direction, float DefaultMagnitude);
	void PlaySwingTrail(float TimeUntilHit);
	virtual bool ResolveChargeConfig(FASBossSpiderChargeConfig& Out) const override;
	virtual AActor* ResolveChargeTarget() const override;
	virtual void StartWindupPresentation() override;
	virtual FGameplayTag GetWindupAudioTag() const override;
	virtual void StartActionPresentation() override;
	virtual void StartRecoveryPresentation() override;
	virtual void OnChargeContact(AActor* Target) override;
	virtual void ApplyChargeDamage(const FASBossSpiderChargeConfig& ChargeConfig, AASMonsterCharacter& Monster) override {}
	virtual bool MoveChargeStep(AASMonsterCharacter& Monster, const FVector& Start, const FVector& End) override;
	virtual bool FindWorldWall(const AASMonsterCharacter& Monster, const FVector& Start,
		const FVector& End, FHitResult& OutHit) const override;
	virtual float GetChargeRecoveryDuration() const override;
	virtual void ApplyLockedFacing() override;
	virtual FGameplayTag GetChargeMoveCueTag() const override { return Config.MoveCueTag; }
	virtual FGameplayTag GetChargeStopCueTag() const override { return Config.StopCueTag; }
private:
	void EmitChargeDust();
	FTimerHandle ChargeDustTimer;
	void StartSwingTrail();
	void EndSwingTrail();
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
	/** 이번 돌진이 플레이어가 아닌 지형지물에 막혀 끝났는지. */
	bool bHitWall = false;
	float WindupScale = 1;
	FTimerHandle UppercutTimer;
	FTimerHandle SwingTrailStartTimer;
	FTimerHandle SwingTrailEndTimer;
};
