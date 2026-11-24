#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayEffectTypes.h"
#include "ASRelicAbilities.generated.h"

class UAbilityTask_WaitGameplayEvent;
class UGameplayEffect;
struct FGameplayEffectRemovalInfo;

/**
 * 유물 패시브 GA 베이스.
 *
 * - 유물 DA(UASRelicDefinition::RelicAbility)에 지정하면 RelicComponent 가 장착 시 플레이어 ASC 에 부여하고,
 *   해제 시 회수한다. 부여되는 즉시 서버에서 자동으로 활성화되어 유물이 장착된 동안 계속 켜져 있다.
 * - 판단(언제 발동할지)은 GA 가, 수치 변화는 GE(ASRelicEffects)가 담당한다.
 * - 사망해도 취소되지 않는다(Ability.Behavior.SurvivesDeath). 리스폰 후에도 그대로 유지된다.
 * - 수치는 각 GA 의 EditDefaultsOnly 프로퍼티. BP 자식(GA_Relic_*)을 만들어 조정할 수 있다.
 */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASRelicPassiveAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UASRelicPassiveAbility();

	virtual void OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	virtual void OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** 디버그 상태 출력용 한 줄 요약 */
	virtual FString GetRelicDebugString() const { return FString(); }

protected:
	/** 자식이 구현: 활성화 시 이벤트 대기/타이머/무한 GE 를 시작한다. */
	virtual void OnRelicStart() {}
	/** 자식이 구현: 해제(또는 취소) 시 자기 상태를 정리한다. GE·타이머·태스크는 베이스가 정리한다. */
	virtual void OnRelicStop() {}

	/** GE 적용. Magnitude/Range 는 SetByCaller, Duration > 0 이면 지속시간을 덮어쓴다. */
	FActiveGameplayEffectHandle ApplyRelicEffect(TSubclassOf<UGameplayEffect> EffectClass, float Magnitude, float Duration = 0.0f, float Range = 0.0f);
	void RemoveRelicEffect(FActiveGameplayEffectHandle& Handle);
	/** 지속형 GE 가 끝나거나 제거될 때 호출될 함수를 등록한다. */
	void BindEffectRemoved(const FActiveGameplayEffectHandle& Handle, TFunction<void()> Callback);

	/** GameplayEvent 대기 태스크를 만든다(반복 수신). EventReceived 에 핸들러를 연결한 뒤 ReadyForActivation 을 부른다. */
	UAbilityTask_WaitGameplayEvent* WaitRelicEvent(const FGameplayTag& EventTag);

	void SetRelicTag(const FGameplayTag& Tag, bool bActive) const;
	void SetRelicTagCount(const FGameplayTag& Tag, int32 Count) const;

	APawn* GetRelicPawn() const;
	UAbilitySystemComponent* GetRelicASC() const;
	bool IsOwnerDead() const;
	double GetNow() const;
	void RelicLog(const FString& Message, const FColor& Color = FColor::Cyan) const;

private:
	void TryActivatePassive(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) const;

	TArray<FActiveGameplayEffectHandle> AppliedEffects;
	bool bRelicRunning = false;
};

// ─────────────────────────────────────────────────────────────
// 1. 마나 30% 이하 → 스킬 피해 증가
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_LowManaSkillDamage : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0", ClampMax = "1"))
	float ManaThreshold = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float SkillDamageBonus = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BonusEffect;

	UASRelicAbility_LowManaSkillDamage();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	void OnManaChanged(const FOnAttributeChangeData& Data);
	void Evaluate();
	FActiveGameplayEffectHandle BonusHandle;
	FDelegateHandle ManaHandle;
	FDelegateHandle MaxManaHandle;
};

// ─────────────────────────────────────────────────────────────
// 2. 평타 3타째 강화
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_ThirdHitBonus : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "2"))
	int32 ComboLength = 3;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float FinisherDamageBonus = 0.5f;
	/** 이 시간 동안 평타가 없으면 콤보 초기화 */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float ComboResetTime = 3.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BonusEffect;

	UASRelicAbility_ThirdHitBonus();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	UFUNCTION()
	void OnBasicAttack(FGameplayEventData Payload);
	int32 Combo = 0;
	uint64 LastFrame = MAX_uint64;
	double LastAttackTime = -1.0;
};

// ─────────────────────────────────────────────────────────────
// 3. 회피 시 마나 회복
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_DodgeRestoreMana : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	/** 최대 마나 대비 회복 비율 */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0", ClampMax = "1"))
	float RestorePercent = 0.1f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float RestoreFlat = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> RestoreEffect;
	/** 회복 시 실행할 GameplayCue (예: GCN_Player_ManaRestore 의 태그) */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (Categories = "GameplayCue"))
	FGameplayTag RestoreCue;

	UASRelicAbility_DodgeRestoreMana();
protected:
	virtual void OnRelicStart() override;
private:
	UFUNCTION()
	void OnDodge(FGameplayEventData Payload);
};

// ─────────────────────────────────────────────────────────────
// 4. 지속 이동 시 피해 스택
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_ContinuousMoveDamage : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	float MovingSpeedThreshold = 20.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0.1"))
	float StackInterval = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "1"))
	int32 MaxStacks = 10;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageBonusPerStack = 0.03f;
	/** 멈춘 뒤 스택이 초기화되기까지의 유예 */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float StopGraceTime = 0.3f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BonusEffect;

	UASRelicAbility_ContinuousMoveDamage();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	void TickMove();
	void SetStacks(int32 NewStacks);
	static constexpr float TickInterval = 0.1f;
	FTimerHandle TickTimer;
	FActiveGameplayEffectHandle BonusHandle;
	float MoveTime = 0.0f;
	float StopTime = 0.0f;
	int32 Stacks = 0;
};

// ─────────────────────────────────────────────────────────────
// 5. 3초 내 5마리 처치 → 버프
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_MultiKillBuff : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0.1"))
	float KillWindow = 3.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "1"))
	int32 RequiredKills = 5;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0.1"))
	float BuffDuration = 5.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageBonus = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BuffEffect;

	UASRelicAbility_MultiKillBuff();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	UFUNCTION()
	void OnEnemyKilled(FGameplayEventData Payload);
	TArray<double> KillTimes;
	FActiveGameplayEffectHandle BuffHandle;
};

// ─────────────────────────────────────────────────────────────
// 6. 미처치 시간 비례 피해 증가
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_NoKillBonusDamage : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageBonusPerSecond = 0.05f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float MaxDamageBonus = 0.5f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float StartDelay = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BonusEffect;

	UASRelicAbility_NoKillBonusDamage();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	UFUNCTION()
	void OnEnemyKilled(FGameplayEventData Payload);
	void TickBonus();
	void ApplyBonus(float Bonus);
	FTimerHandle TickTimer;
	FActiveGameplayEffectHandle BonusHandle;
	double LastKillTime = 0.0;
	float CurrentBonus = 0.0f;
};

// ─────────────────────────────────────────────────────────────
// 7. 피격 시 광역 반사 (쿨타임)
// ─────────────────────────────────────────────────────────────
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_TakeDamageAoE : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float Radius = 500.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float FlatDamage = 30.0f;
	/** 받은 피해 × 이 값만큼 추가 반사 */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageTakenRatio = 1.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float ReflectCooldown = 30.0f;
	/** 비우면 UASItemDamageEffect(Data.Damage SetByCaller) */
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> DamageEffect;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (Categories = "GameplayCue"))
	FGameplayTag ReflectCue;

	UASRelicAbility_TakeDamageAoE();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	UFUNCTION()
	void OnTakeDamage(FGameplayEventData Payload);
	void ExecuteReflect(float DamageTaken);
	void EndCooldown();
	FTimerHandle CooldownTimer;
	double CooldownEndTime = 0.0;
};

// ─────────────────────────────────────────────────────────────
// 8 / 9. 거리 기반 피해 증가 (공통 베이스)
// ─────────────────────────────────────────────────────────────
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASRelicAbility_DistanceDamageBase : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	/** 기준 거리(cm). 원거리는 이상, 근거리는 이하일 때 적용 */
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DistanceThreshold = 700.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageBonus = 0.25f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> BonusEffect;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
	virtual FGameplayTag GetStateTag() const { return FGameplayTag(); }
	virtual const TCHAR* GetLabel() const { return TEXT(""); }
private:
	FActiveGameplayEffectHandle BonusHandle;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_FarDistanceDamage : public UASRelicAbility_DistanceDamageBase
{
	GENERATED_BODY()
public:
	UASRelicAbility_FarDistanceDamage();
protected:
	virtual FGameplayTag GetStateTag() const override;
	virtual const TCHAR* GetLabel() const override { return TEXT("8 원거리"); }
};

UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_CloseDistanceDamage : public UASRelicAbility_DistanceDamageBase
{
	GENERATED_BODY()
public:
	UASRelicAbility_CloseDistanceDamage();
protected:
	virtual FGameplayTag GetStateTag() const override;
	virtual const TCHAR* GetLabel() const override { return TEXT("9 근거리"); }
};

// ─────────────────────────────────────────────────────────────
// 10. 처치 시 랜덤 능력치 버프
// ─────────────────────────────────────────────────────────────
UENUM(BlueprintType)
enum class EASRelicRandomStat : uint8
{
	None,
	Damage,
	MoveSpeed,
	DamageReduction
};

UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAbility_RandomStatOnKill : public UASRelicPassiveAbility
{
	GENERATED_BODY()
public:
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0.1"))
	float BuffDuration = 5.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float DamageBonus = 0.2f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0"))
	float MoveSpeedBonus = 75.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic", meta = (ClampMin = "0", ClampMax = "0.9"))
	float DamageReductionBonus = 0.15f;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> DamageEffect;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> MoveSpeedEffect;
	UPROPERTY(EditDefaultsOnly, Category = "Relic")
	TSubclassOf<UGameplayEffect> DamageReductionEffect;

	UASRelicAbility_RandomStatOnKill();
	virtual FString GetRelicDebugString() const override;
protected:
	virtual void OnRelicStart() override;
	virtual void OnRelicStop() override;
private:
	UFUNCTION()
	void OnEnemyKilled(FGameplayEventData Payload);
	void ApplyStat(EASRelicRandomStat Stat);
	void OnBuffEnded();
	EASRelicRandomStat ActiveStat = EASRelicRandomStat::None;
	FActiveGameplayEffectHandle BuffHandle;
	double BuffEndTime = 0.0;
};
