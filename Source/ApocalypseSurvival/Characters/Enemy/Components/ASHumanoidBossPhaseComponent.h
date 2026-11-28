#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayEffect.h"
#include "Characters/Enemy/Components/ASMonsterPatternPolicy.h"
#include "ASHumanoidBossPhaseComponent.generated.h"

class UAnimMontage;
struct FGameplayTag;
struct FASMonsterPatternEntry;
struct FASCombatTargetQuery;

UENUM(BlueprintType)
enum class EASHumanoidBossStage : uint8
{
	OneHand,
	OneHandEnraged,
	Transition,
	TwoHand,
	Dead
};

USTRUCT()
struct FASHumanoidBossPhaseState
{
	GENERATED_BODY()
	UPROPERTY() EASHumanoidBossStage Stage = EASHumanoidBossStage::OneHand;
	UPROPERTY() float StartServerTime = 0.0f;
	/** Montage position the transition starts from; skips the hurt clip when the grip change was not caused by a fresh hit. */
	UPROPERTY() float StartOffset = 0.0f;
};

/**
 * Stage speed as a compound multiplier, so the definition's Move Speed stays the attribute base
 * and other multiplicative effects (guard, slows) scale the stage speed instead of replacing it.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASHumanoidBossPhaseSpeedEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UASHumanoidBossPhaseSpeedEffect();
	static FGameplayTag GetMultiplierTag();
};

/** Server-owned progression; attached only to the humanoid boss Blueprint. */
UCLASS(ClassGroup=(Enemy), meta=(BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASHumanoidBossPhaseComponent : public UActorComponent, public IASMonsterPatternPolicy
{
	GENERATED_BODY()
public:
	UASHumanoidBossPhaseComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	static bool IsBasicMelee(FGameplayTag PatternId);
	// IASMonsterPatternPolicy
	virtual void OnPatternStarted(FGameplayTag PatternId) override;
	virtual float GetSelectionWeight(const FASMonsterPatternEntry& Pattern) const override;
	virtual bool AllowsPattern(const FASMonsterPatternEntry& Pattern) const override;
	/** Basic melee chains without the shared post-attack recovery. */
	virtual float GetPostAttackRecovery(FGameplayTag PatternId, float DefaultRecovery) const override;
	void ReportHit(AActor* Player, bool bInvulnerable);
	/**
	 * 지정한 시간 동안 다음 패턴을 점프 공격으로 몰아 준다(서버). 돌진 패턴은 제외하고, 점프 공격이 범위나 쿨타임 때문에
	 * 고를 수 없으면 다른 패턴으로 넘어가 보스가 멈춰 서지 않는다. 다음 패턴이 시작되면 해제된다.
	 */
	void QueueLeapFollowUp(float Duration);
	bool IsLeapFollowUpActive() const;
	/**
	 * 지정한 시간 동안 다음 패턴을 돌진으로 몰아 주고, 그 돌진의 선딜을 WindupScale배로 줄인다(서버). 돌진을 고를 수 없으면
	 * 다른 패턴으로 넘어가며, 다음 패턴이 시작되면 해제된다.
	 */
	void QueueChargeFollowUp(float Duration, float WindupScale);
	bool IsChargeFollowUpActive() const;
	/** 돌진 연계가 유효하면 그 선딜 배율, 아니면 1. */
	float GetChargeFollowUpWindupScale() const { return IsChargeFollowUpActive() ? ChargeFollowUpWindupScale : 1.0f; }
	UFUNCTION(BlueprintPure) bool IsTwoHanded() const { return State.Stage == EASHumanoidBossStage::TwoHand; }
	UFUNCTION(BlueprintPure) EASHumanoidBossStage GetStage() const { return State.Stage; }
	static EASHumanoidBossStage DesiredStage(float HealthPercent);
	static EASHumanoidBossStage DesiredStage(float HealthPercent, float TwoHandHealthThreshold);
	float GetTwoHandHealthThreshold() const { return TwoHandHealthThreshold; }
	void SetGuarding(bool bValue);
	void SetGuarding(bool bValue, float InGuardBreakHealthFill);
	float GetGuardBreakHealthFill() const { return GuardBreakHealthFill; }
	void FaceTarget(AActor* Target);
	void StopForAttackWindup();
	float GetAttackWindupScale() const { return State.Stage == EASHumanoidBossStage::OneHandEnraged ? 0.8f : 1.0f; }
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnOneHandLeft;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnOneHandRight;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnTwoHandLeft;
	UPROPERTY(EditAnywhere, Category="Phase|Turn") TObjectPtr<UAnimMontage> TurnTwoHandRight;
	bool IsGuarding() const { return bGuarding; }
	UPROPERTY(EditAnywhere, Category="Phase|Dodge", meta=(ClampMin="0", ClampMax="1")) float DodgeChance = 0.2f;
	/** Multiplier of the definition's Move Speed while walking (DA_HumanoidBoss 180 -> 360). */
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="0.01")) float WalkSpeedMultiplier = 2.0f;
	/** Multiplier of the definition's Move Speed while running (DA_HumanoidBoss 180 -> 648). */
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="0.01")) float RunSpeedMultiplier = 3.6f;
	/** Health fraction at which the boss changes to its two-handed phase. */
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="0.01", ClampMax="0.99", Units="Percent", ToolTip="Health fraction where the boss changes to its two-handed phase.")) float TwoHandHealthThreshold = 0.5f;
	float GetStageSpeedMultiplier(EASHumanoidBossStage Stage) const;
	/** 켜면 두 손 전환 지점(최대 체력 x Two Hand Health Threshold)까지만 한 번에 깎이고, 전환 연출이 끝나 두 손 단계가 되기 전까지는 공격 한 번당 Transition Chip Damage까지만 들어간다. */
	UPROPERTY(EditAnywhere, Category="Phase|Transition Guard") bool bProtectUntilPhaseChange = true;
	/** 전환 지점에 닿은 뒤 전환 연출이 끝날 때까지, 공격 한 번이 줄 수 있는 최대 피해. 체력 6000 기준 3이면 거의 닳지 않는다. */
	UPROPERTY(EditAnywhere, Category="Phase|Transition Guard", meta=(ClampMin="0.0", EditCondition="bProtectUntilPhaseChange", ToolTip="Maximum damage one hit can deal from reaching the two-hand threshold until the transition montage ends.")) float TransitionChipDamage = 3.0f;
	/** 서버. 현재 단계에 따라 들어오는 피해를 줄인다. 보호가 꺼져 있거나 두 손 단계 이후면 그대로 돌려준다. */
	float ClampIncomingDamage(float Damage, float Health, float MaxHealth) const;
	static float ClampDamageForPhaseGate(float Damage, float Health, float MaxHealth, float TwoHandThreshold, float ChipDamage, EASHumanoidBossStage Stage);
	UPROPERTY(EditAnywhere, Category="Phase") TObjectPtr<UAnimMontage> TransitionMontage;
	/** 보스가 쓰러질 때 재생하는 사망 몽타주. 비어 있으면 아무것도 하지 않는다. 마지막 자세를 유지하려면 몽타주의 Enable Auto Blend Out을 끄고, 몬스터 정의의 Death Despawn Delay를 몽타주 길이보다 길게 둔다. */
	UPROPERTY(EditAnywhere, Category="Phase|Death") TObjectPtr<UAnimMontage> DeathMontage;
	/** After an attack that crossed 50 percent, the boss only chases this long waiting for another hit before changing grips without the hurt reaction. */
	UPROPERTY(EditAnywhere, Category="Phase", meta=(ClampMin="0")) float DeferredGripWindow = 2.0f;
	/** Transition montage position where the hurt clip ends and the grip change begins. */
	float GetTransitionHurtSkipOffset() const;
protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	friend class FASHumanoidBossPhaseTest;
	friend class FASHumanoidBossComboTest;
	friend class FASHumanoidBossChargeTest;
	friend class FASHumanoidBossLeapTest;
	friend class FASHumanoidBossBasicTempoTest;
	UFUNCTION(NetMulticast, Unreliable) void MulticastDebugMessage(const FString& Message, bool bHit);
	UFUNCTION(NetMulticast, Reliable) void MulticastPlayDeath(UAnimMontage* Montage);
	void HandleMonsterDied();
	FDelegateHandle DeathDelegate;
	UFUNCTION(NetMulticast, Reliable) void MulticastRecoveryTurn(UAnimMontage* Montage, float PlayRate);
	void BeginRecoveryTurn(AActor* Target);
	void StopRecoveryTurn();
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> PlayingTurn;
	bool bWasAttacking = false, bRecoveryTurning = false;
	float TurnStartYaw = 0, TurnEndYaw = 0, TurnElapsed = 0, TurnDuration = 0;
	uint8 TurnSavedMode = 0, TurnSavedCustomMode = 0;
	int32 ConsecutiveBasicAttacks = 0;
	/** 점프 공격 연계가 유효한 마지막 월드 시간(초). 0이면 꺼짐. */
	double LeapFollowUpExpire = 0.0;
	/** 돌진 연계가 유효한 마지막 월드 시간(초)과 그 돌진의 선딜 배율. */
	double ChargeFollowUpExpire = 0.0;
	float ChargeFollowUpWindupScale = 1.0f;
	void SetStage(EASHumanoidBossStage Stage, float StartOffset = 0.0f);
	/** Set when 50 percent was crossed during an attack past its windup; the grip change waits for the next hit or DeferredGripWindow. */
	bool bDeferredGrip = false, bDeferredGripWaiting = false;
	float DeferredGripStart = 0.0f, DeferredGripHealth = 0.0f;
	/** Cancels the active pattern when it has not reached its first hit yet; true when no pattern remains active. */
	bool CancelPatternInWindup(class AASMonsterCharacter& Monster);
	void ApplyStageSpeed(EASHumanoidBossStage Stage);
	void RemoveStageSpeed();
	FActiveGameplayEffectHandle StageSpeedEffect;
	UFUNCTION() void OnRep_State();
	float ServerTime() const;
	UPROPERTY(ReplicatedUsing=OnRep_State) FASHumanoidBossPhaseState State;
	UPROPERTY(Replicated) bool bGuarding = false;
	UPROPERTY(Replicated) float GuardBreakHealthFill = 0.0f;
	FDelegateHandle ThreatDelegate;
	TWeakObjectPtr<AActor> FacingTarget;
	void OnSkillThreat(const FASCombatTargetQuery& Threat);
	FDelegateHandle ContactDelegate;
	void OnPlayerDamageContact(AActor* Instigator, AActor* Target, bool bInvulnerable);
	bool bAppliedInitialSpeed = false;
};
