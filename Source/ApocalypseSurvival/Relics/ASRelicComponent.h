#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectTypes.h"
#include "GAS/ASAbilitySet.h"
#include "Relics/Data/ASRelicDefinition.h"
#include "ASRelicComponent.generated.h"

class UASAbilitySystemComponent;
class UGameplayEffect;
struct FGameplayEffectSpec;
struct FOnAttributeChangeData;

USTRUCT()
struct FASAppliedRelic
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UASRelicDefinition> Definition = nullptr;

    UPROPERTY()
    FASAbilitySet_GrantedHandles GrantedHandles;
};

/** 10번 유물이 굴리는 랜덤 능력치 종류. */
UENUM(BlueprintType)
enum class EASRelicRandomStat : uint8
{
    None,
    Damage,          // 주는 피해 증가
    MoveSpeed,       // 이동 속도 증가
    DamageReduction  // 받는 피해 감소
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASRelicLoadoutChanged);

/**
 * Per-player, per-run relic slots and passive GameplayEffect grants.
 *
 * 소유자는 AASPlayerState 다. 아바타(캐릭터)는 GetRelicPawn() 으로 얻는다.
 * 모든 판정은 서버에서만 한다. 클라이언트는 복제된 Loose 태그로 UI/연출만 처리한다.
 *
 * 피해 보정 흐름
 *  - Actor 대상: UASHealthAttributeSet::PreGameplayEffectExecute -> ModifyOutgoingDamage (상태 + 거리 배율)
 *  - Mass 대상 : UASCombatTargetSubsystem::CalculateDamageMagnitude -> GetOutgoingStateMultiplier (상태 배율)
 *               UASMassMonsterSubsystem 루프                         -> GetDistanceDamageMultiplier (거리 배율)
 *  - 평타 3타  : UASItemAbilityLibrary::MakeWeaponHitEffectSpecs -> ConsumeBasicAttackMultiplier (스펙에 굽는다)
 */
UCLASS(ClassGroup = (Relics), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASRelicComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr int32 DefaultSlotCount = 2;
    static constexpr int32 MaximumSlotCount = 3;

    UASRelicComponent();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    /** Pawn / PlayerState / Controller / 투사체(Owner·Instigator 체인) 어느 것을 넣어도 유물 컴포넌트를 찾아 준다. */
    static UASRelicComponent* FindRelicComponent(const AActor* Actor);

    /** Server-only. Adds a relic and applies its passive effects to the owning PlayerState ASC. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool EquipRelic(UASRelicDefinition* Definition, FString& OutError);

    /** Server-only. Removes one relic and only the effects it granted. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool UnequipRelic(FName RelicId);

    /** Server-only. Slot upgrades may increase capacity from two to three during this run. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool SetSlotCount(int32 NewSlotCount);

    /** Clears equipped relics, granted effects and slot upgrades at match end. */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    void ResetForNewMatch();

    UFUNCTION(BlueprintPure, Category = "Relics")
    TArray<UASRelicDefinition*> GetEquippedRelics() const;

    UFUNCTION(BlueprintPure, Category = "Relics")
    int32 GetSlotCount() const { return SlotCount; }

    UFUNCTION(BlueprintPure, Category = "Relics")
    bool HasRelic(FName RelicId) const;

    UPROPERTY(BlueprintAssignable, Category = "Relics")
    FASRelicLoadoutChanged OnRelicLoadoutChanged;

    // --- 외부 이벤트 수신 (서버에서만 동작, 클라이언트 호출은 무시) ---

    /** 5, 6, 10번. ASCombatEvents::ReportEnemyKilled 가 호출한다 (Actor·Mass 몬스터 공통). */
    UFUNCTION(BlueprintCallable, Category = "Relics|Events")
    void OnRelicEvent_EnemyKilled();

    /** 3번. UASGameplayAbility_Dodge::PerformDodge 가 서버에서 호출한다. */
    UFUNCTION(BlueprintCallable, Category = "Relics|Events")
    void OnRelicEvent_Dodge();

    /** 7번. AASPlayerCharacter::HandleHealthChangedForHitReact 가 호출한다. */
    UFUNCTION(BlueprintCallable, Category = "Relics|Events")
    void OnRelicEvent_TakeDamage(float DamageTaken = 0.0f);

    /** 2번. 평타 1회마다 호출하면 3타째일 때 배율을 돌려준다. 같은 프레임의 반복 호출(샷건 펠릿)은 1타로 친다. */
    float ConsumeBasicAttackMultiplier();

    // --- 피해 배율 질의 ---

    /** Actor 대상 피해: 상태 배율 × 거리 배율. 양수 피해량을 받아 보정된 양수 피해량을 돌려준다. */
    float ModifyOutgoingDamage(float Damage, const FGameplayEffectSpec& Spec, const AActor* Target) const;

    /** 대상 위치와 무관한 배율(1, 4, 5, 6, 10번). bIsSkillDamage 는 1번에만 쓰인다. OutBreakdown 에 항목별 배율을 적는다. */
    float GetOutgoingStateMultiplier(bool bIsSkillDamage, FString* OutBreakdown = nullptr) const;

    /** 대상 위치에 따른 배율(8, 9번). */
    float GetDistanceDamageMultiplier(const FVector& TargetLocation, FString* OutBreakdown = nullptr) const;

    // --- 디버그 로그 ---
    /** 콘솔 변수 as.Relic.Debug (0=끔, 1=이벤트+보정된 피해, 2=모든 피해/Mass 개별 대상까지). */
    static int32 GetDebugLevel();

    /** LogASRelic 출력 + 화면 메시지. as.Relic.Debug 가 0 이면 아무것도 하지 않는다. */
    void RelicLog(const FString& Message, const FColor& Color = FColor::Cyan) const;

    /** 스펙이 스킬(UASSkillAbility) 에서 만들어졌는지. */
    static bool IsSkillDamageSpec(const FGameplayEffectSpec& Spec);

    UFUNCTION(BlueprintPure, Category = "Relics|Debug")
    int32 GetMoveStackCount() const { return MoveStack; }

    UFUNCTION(BlueprintPure, Category = "Relics|Debug")
    EASRelicRandomStat GetActiveRandomStat() const { return ActiveRandomStat; }

    /** 디버그 명령 전용. 켜면 슬롯 수 제한 없이 장착된다(DebugRelicEquip All). */
    void SetDebugIgnoreSlotLimit(const bool bIgnore) { bDebugIgnoreSlotLimit = bIgnore; }

    /** 디버그 명령 전용. 장착 유물과 런타임 상태를 한 줄로 만든다. */
    FString GetDebugStatusString() const;

    // ───────── 밸런스 값 (BP 자식이나 PlayerState BP 디테일에서 조정) ─────────

    /** 1. 마나 비율이 이 값 이하이면 스킬 피해 증가 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|1 LowMana", meta = (ClampMin = "0", ClampMax = "1"))
    float LowManaThreshold = 0.3f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|1 LowMana", meta = (ClampMin = "1"))
    float LowManaSkillDamageMultiplier = 1.3f;

    /** 2. N번째 평타마다 배율 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|2 ThirdHit", meta = (ClampMin = "2"))
    int32 ThirdHitComboLength = 3;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|2 ThirdHit", meta = (ClampMin = "1"))
    float ThirdHitDamageMultiplier = 1.5f;
    /** 이 시간 동안 평타가 없으면 콤보 카운트 초기화 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|2 ThirdHit", meta = (ClampMin = "0"))
    float ThirdHitComboResetTime = 3.0f;

    /** 3. 회피 시 최대 마나 대비 회복 비율 + 고정 회복량 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|3 Dodge", meta = (ClampMin = "0", ClampMax = "1"))
    float DodgeManaRestorePercent = 0.1f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|3 Dodge", meta = (ClampMin = "0"))
    float DodgeManaRestoreFlat = 0.0f;

    /** 4. 이동 판정 속도(cm/s), 스택 간격(초), 최대 스택, 스택당 피해 증가, 멈춘 뒤 유예 시간 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|4 Moving")
    float MovingSpeedThreshold = 20.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|4 Moving", meta = (ClampMin = "0.05"))
    float MovingStackInterval = 1.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|4 Moving", meta = (ClampMin = "1"))
    int32 MovingMaxStacks = 10;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|4 Moving", meta = (ClampMin = "0"))
    float MovingDamagePerStack = 0.03f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|4 Moving", meta = (ClampMin = "0"))
    float MovingStopGraceTime = 0.3f;

    /** 5. Window 초 안에 KillCount 마리 처치 -> Duration 초 동안 피해 배율 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|5 MultiKill", meta = (ClampMin = "0.1"))
    float MultiKillWindow = 3.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|5 MultiKill", meta = (ClampMin = "1"))
    int32 MultiKillRequiredKills = 5;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|5 MultiKill", meta = (ClampMin = "0.1"))
    float MultiKillBuffDuration = 5.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|5 MultiKill", meta = (ClampMin = "1"))
    float MultiKillDamageMultiplier = 1.25f;

    /** 6. 미처치 시간 1초당 피해 증가율, 최대 증가율, 시작 지연 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|6 NoKill", meta = (ClampMin = "0"))
    float NoKillDamagePerSecond = 0.05f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|6 NoKill", meta = (ClampMin = "0"))
    float NoKillMaxBonus = 0.5f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|6 NoKill", meta = (ClampMin = "0"))
    float NoKillStartDelay = 1.0f;

    /** 7. 피격 반사: 반경, 고정 피해, 받은 피해 비례 계수, 쿨타임 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE", meta = (ClampMin = "0"))
    float ReflectRadius = 500.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE", meta = (ClampMin = "0"))
    float ReflectFlatDamage = 30.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE", meta = (ClampMin = "0"))
    float ReflectDamageTakenRatio = 1.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE", meta = (ClampMin = "0"))
    float ReflectCooldown = 30.0f;
    /** 비우면 UASItemDamageEffect(Data.Damage SetByCaller) 를 쓴다. 반드시 UASDamageGameplayEffect 계열이어야 한다. */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE")
    TSubclassOf<UGameplayEffect> ReflectDamageEffectClass;
    /** 반사 발동 시 아바타 위치에서 실행할 GameplayCue (선택) */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|7 TakeDamageAoE", meta = (Categories = "GameplayCue"))
    FGameplayTag ReflectGameplayCue;

    /** 8. 이 거리(cm) 이상이면 원거리 배율 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|8 Far", meta = (ClampMin = "0"))
    float FarDistanceThreshold = 700.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|8 Far", meta = (ClampMin = "1"))
    float FarDistanceDamageMultiplier = 1.25f;

    /** 9. 이 거리(cm) 이하이면 근접 배율 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|9 Close", meta = (ClampMin = "0"))
    float CloseDistanceThreshold = 300.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|9 Close", meta = (ClampMin = "1"))
    float CloseDistanceDamageMultiplier = 1.25f;

    /** 10. 처치 시 랜덤 능력치 버프 */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|10 RandomStat", meta = (ClampMin = "0.1"))
    float RandomStatDuration = 5.0f;
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|10 RandomStat", meta = (ClampMin = "1"))
    float RandomStatDamageMultiplier = 1.2f;
    /** MoveSpeed 어트리뷰트에 더하는 값(cm/s) */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|10 RandomStat", meta = (ClampMin = "0"))
    float RandomStatMoveSpeedBonus = 75.0f;
    /** DamageReduction 어트리뷰트에 더하는 값 (0.15 = 15%) */
    UPROPERTY(EditDefaultsOnly, Category = "Relics|Tuning|10 RandomStat", meta = (ClampMin = "0", ClampMax = "0.9"))
    float RandomStatDamageReductionBonus = 0.15f;

private:
    UASAbilitySystemComponent* GetRelicASC() const;
    APawn* GetRelicPawn() const;
    bool HasServerAuthority() const;
    void RemoveAppliedRelic(FName RelicId);
    void CleanupRelicRuntimeState(FName RelicId);
    void SetLooseTagActive(const FGameplayTag& Tag, bool bActive) const;

    void TickMovingStacks(float DeltaTime, UASAbilitySystemComponent& ASC);
    void ExecuteReflectAoE(float DamageTaken);
    void StartRandomStat(EASRelicRandomStat Stat);
    void EndRandomStat();

    UFUNCTION()
    void OnRep_EquippedRelics();

    void CheckManaThresholdForRelic(const FOnAttributeChangeData& Data);

    UPROPERTY(ReplicatedUsing = OnRep_EquippedRelics)
    TArray<TObjectPtr<UASRelicDefinition>> EquippedRelics;

    UPROPERTY(ReplicatedUsing = OnRep_EquippedRelics)
    int32 SlotCount = DefaultSlotCount;

    UPROPERTY(Transient)
    TArray<FASAppliedRelic> AppliedRelics;

    bool bDebugIgnoreSlotLimit = false;

    // --- 런타임 상태 (서버 전용, 플레이어마다 별도) ---
    FDelegateHandle ManaChangedDelegateHandle;

    // 2
    int32 BasicAttackCombo = 0;
    uint64 LastBasicAttackFrame = MAX_uint64;
    float LastBasicAttackMultiplier = 1.0f;
    double LastBasicAttackTime = -1.0;

    // 4
    float MoveTimer = 0.0f;
    float MoveStopTimer = 0.0f;
    int32 MoveStack = 0;

    // 5
    TArray<double> RecentKillTimes;
    float MultiKillBuffRemaining = 0.0f;

    // 6
    float TimeWithoutKill = 0.0f;

    // 7
    float ReflectCooldownRemaining = 0.0f;
    FTimerHandle ReflectTimerHandle;

    // 10
    EASRelicRandomStat ActiveRandomStat = EASRelicRandomStat::None;
    float RandomStatRemaining = 0.0f;
    float AppliedMoveSpeedBonus = 0.0f;
    float AppliedDamageReductionBonus = 0.0f;
};
