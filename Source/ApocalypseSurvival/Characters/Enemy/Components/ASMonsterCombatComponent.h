#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "GameplayAbilitySpec.h"
#include "GameplayTagContainer.h"
#include "ASMonsterCombatComponent.generated.h"

class UASAbilitySystemComponent;
struct FAbilityEndedData;

/**
 * 공격 사거리를 확인하고, 공격 Ability 의 활성화를 태그로 요청한다.
 */
UCLASS(ClassGroup = (Enemy), BlueprintType, meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASMonsterCombatComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UASMonsterCombatComponent();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:

    void Configure(float InAttackRange, FGameplayTag InAttackAbilityTag);

    /** Resolver가 확정한 PatternSet과 그 순서에 대응하는 Ability Spec Handle을 등록한다. */
    void ConfigurePatterns(const TArray<FASMonsterPatternEntry>& InPatterns,
        const TArray<FGameplayAbilitySpecHandle>& InAbilityHandles,
        EASMonsterPatternSelectionPolicy InSelectionPolicy = EASMonsterPatternSelectionPolicy::WeightedRandom);

    /** Encounter-level behavior from the definition's PatternSet; shared code reads this instead of checking boss types. */
    void SetPatternBehavior(const FASMonsterPatternBehavior& InBehavior) { PatternBehavior = InBehavior; }
    const FASMonsterPatternBehavior& GetPatternBehavior() const { return PatternBehavior; }
    /** First owner component implementing IASMonsterPatternPolicy, resolved once per pattern configuration. */
    class IASMonsterPatternPolicy* GetPatternPolicy() const;

    /** 기존 Blueprint Telegraph 래퍼의 직렬화 호환용이다. 새 PatternSet Ability는 사용하지 않는다. */
    void ConfigureLegacyTelegraphPatterns(const TArray<FASMonsterAttackPattern>& InPatterns);

	/** PatternSet이 일반 패턴 사이의 공통 대기 시간을 서버에서 설정한다. */
    void SetInterPatternDelay(float InInterPatternDelay);

    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    float GetAttackRange() const { return AttackRange; }

    /**
     * 가중치 기반 일반 선택에 참여하는 Pattern의 유효 최대 표면 사거리다.
	 * false면 StateTree 명시 요청 전용 Pattern뿐이므로 기존 Definition 기반 이동 거리를 유지한다.
     */
    bool TryGetAutonomousPatternApproachRange(float& OutRange, const AActor* Target = nullptr) const;

    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    FGameplayTag GetAttackAbilityTag() const { return AttackAbilityTag; }

    /** 패턴 목록을 사용 중인지. 비어 있으면 기존 단일 공격 경로를 유지한다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    bool UsesAttackPatterns() const { return !AttackPatterns.IsEmpty(); }

	TArray<FGameplayTag> GetDebugAvailablePatternIds() const;
	void SetDebugLockedPatternId(FGameplayTag PatternId);
	FGameplayTag GetDebugLockedPatternId() const;

    /** 현재 몬스터의 체력 비율 (0.0 ~ 1.0)을 반환한다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    float GetHealthPercent() const;

    /** 두 캡슐 표면 사이의 수평 거리가 사거리 안이면 true. 높이 차이는 무시한다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    bool IsTargetInAttackRange(const AActor* Target) const;

    /** 현재 거리·패턴 쿨다운·공용 후딜 기준으로 공격을 요청할 수 있는지 검사한다. */
    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    bool CanRequestAttack(const AActor* Target) const;

    /**
     * 서버 전용. 타깃이 사거리 안이면 공격 Ability 활성화를 요청한다.
     * 반환값은 Ability 가 실제로 시작됐는지 여부다.
     */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy|Combat")
    bool TryRequestAttack(AActor* Target);

    /**
     * 서버 전용. PatternId에 해당하는 한 가지 패턴이 현재 실행 가능한지 검사한다.
	 * SelectionWeight가 0인 패턴도 검사한다. StateTree가 랜덤 후보에서 제외한 특수기를
     * 정해진 전투 상황에만 실행할 때 사용한다.
     */
    UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
    bool CanRequestPatternById(FGameplayTag PatternId, const AActor* Target) const;

	/** 현재 실행 가능한 패턴 중 엘리트 우선순위가 가장 높은 ID를 반환한다. */
	FGameplayTag SelectElitePattern(const AActor* Target) const;

	/** 실행 가능한 패턴이 없고 타깃이 접근 기준 거리 밖에 있으면 true. */
	bool ShouldApproachForElitePattern(const AActor* Target) const;

    /**
     * 현재 즉시 실행 가능한 AllowedPatternIds 중 하나를 서버 가중 선택한다.
     * 이동이나 패턴 예약은 수행하지 않으며, 선택 결과는 Ability 활성화 전까지 임시 후보일 뿐이다.
     */
    bool SelectWeightedExecutablePattern(const AActor* Target,
        const TArray<FGameplayTag>& AllowedPatternIds,
        FGameplayTag LastStartedPatternId,
        FGameplayTag PreviousStartedPatternId,
        float SamePatternRepeatMultiplier,
        float RecentPatternRepeatMultiplier,
        bool bRequirePositiveSelectionWeight,
        FGameplayTag& OutPatternId) const;

	/**
	 * 거리 조건만 제외하면 해당 패턴을 시작할 수 있는지 검사한다.
	 * StateTree가 공용 후딜이나 개별 쿨다운 중인 패턴을 미리 위해 이동하는 것을 막는다.
	 */
	UFUNCTION(BlueprintPure, Category = "Enemy|Combat")
	bool CanPreparePatternById(FGameplayTag PatternId, const AActor* Target) const;

    /**
     * 서버 전용. PatternId에 해당하는 패턴 하나만 활성화한다.
     * 일반 TryRequestAttack과 달리 가중치 추첨을 하지 않으며, SelectionWeight가 0이어도 실행 가능하다.
     */
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy|Combat")
    bool TryRequestPatternAttackById(FGameplayTag PatternId, AActor* Target);

	/**
	 * TryRequestPatternAttackById/TryRequestAttack이 Ability를 동기 활성화하는 동안의 정확한 요청 대상이다.
	 * Ability는 활성화가 끝난 뒤 이 값을 보관하지 말고 자신의 Weak Target으로 스냅샷해야 한다.
	 */
	AActor* GetRequestedPatternTarget() const { return RequestedPatternTarget.Get(); }

	/** StateTree가 성공한 패턴만 관찰해 그룹 실행 간격과 교대 상태를 갱신하는 데 사용한다. */
	uint32 GetPatternStartSerial() const { return PatternStartSerial; }
	FGameplayTag GetLastStartedPatternId() const { return LastStartedPatternId; }
	FGameplayAbilitySpecHandle GetActivePatternAbilityHandle() const { return ActivePatternAbilityHandle; }

	/** 쿨다운과 무관하게 해당 PatternId의 거리 조건만 검사한다. */
	bool IsTargetInPatternRangeById(FGameplayTag PatternId, const AActor* Target) const;

	/** StateTree 이동이 접근과 후퇴를 모두 판단할 수 있게 패턴의 유효 표면 거리 범위를 반환한다. */
	bool TryGetPatternRangeById(FGameplayTag PatternId, float& OutMinRange, float& OutMaxRange) const;

	/**
	 * StateTree Task 재진입과 무관하게 유지되어야 하는 전술 이동 이력을 반환한다.
	 * MoveMode는 StateTree 쪽 EASMonsterTacticalMoveMode의 uint8 값이다.
	 */
	void GetTacticalMovementHistory(uint8& OutLastMoveMode, int32& OutConsecutiveMoveCount,
		double& OutNextDisengageAllowedTime) const;

	/** 새 전술 이동 결정을 기록한다. 같은 이동의 무한 반복과 연속 후퇴를 제한하는 데 사용한다. */
	void RecordTacticalMovement(uint8 MoveMode, double InNextDisengageAllowedTime);

	/** PatternSet을 다시 설정할 때 이전 전투의 전술 이동 이력을 제거한다. */
	void ResetTacticalMovementHistory();

	/**
	 * 초근접 압박을 히스테리시스 거리로 누적한다. GlobalTask가 지속 호출하며,
	 * StateTree leaf 재진입과 무관하게 Actor 소유 컴포넌트에 상태를 유지한다.
	 */
	void UpdateCloseEscapePressure(AActor* Target, float EnterDistance, float ExitDistance,
		float RequiredDuration);
	void UpdateConfiguredCloseCounterPressure(AActor* Target);

	bool IsCloseEscapeReady() const { return bCloseEscapeReady; }

	/** 실제 CloseEscape 패턴 시작을 관찰했을 때 압박을 소비하고 전용 쿨다운을 시작한다. */
	void ConsumeCloseEscapePressure(float Cooldown);

	void ResetCloseEscapePressure();

	/**
	 * Pattern의 FacingPolicy에 따라 타깃 정면으로 회전시키고 정렬 완료 여부를 반환한다.
	 * 정렬이 끝나기 전에는 Pattern Ability를 활성화하지 않는 공통 준비 단계다.
	 */
	bool PreparePatternFacingById(FGameplayTag PatternId, const AActor* Target,
		float DegreesPerSecond = 180.0f, float ToleranceDegrees = 2.0f);

	/** StateTree의 패턴 방향 준비가 일반 전투 주시보다 회전 우선권을 갖는 동안 설정한다. */
	void SetPatternFacingPreparationActive(bool bActive) { bPatternFacingPreparationActive = bActive; }
	bool IsPatternFacingPreparationActive() const { return bPatternFacingPreparationActive; }

    /** 패턴 Ability가 아직 실행 중인지. 즉발 패턴은 활성화 직후 false가 될 수 있다. */
    bool IsPatternAttackActive() const;

	/** 기존 StateTree Task 호환용이다. 실제 종료와 공용 후딜은 OnAbilityEnded 경로가 소유한다. */
    void NotifyPatternAttackFinished();

    // --- 장판 표시 및 타격 래퍼 함수 선언 ---
    void ShowTelegraphForPattern(int32 PatternIndex);
    void HideTelegraph();
    void ApplyPatternDamage(int32 PatternIndex);

private:
    UASAbilitySystemComponent* GetOwnerAbilitySystemComponent() const;
    bool IsPatternInRange(const FASMonsterPatternEntry& Pattern, const AActor* Target) const;
    bool IsPatternReady(int32 PatternIndex, double CurrentTime, bool bRequireSelectionWeight = true) const;
    int32 FindPatternIndexById(FGameplayTag PatternId) const;
	bool PreparePatternFacingAtIndex(int32 PatternIndex, const AActor* Target,
		float DegreesPerSecond, float ToleranceDegrees);
	bool CanPreparePatternAtIndex(int32 PatternIndex, const AActor* Target, bool bRequireSelectionWeight) const;
    bool CanRequestPatternAtIndex(int32 PatternIndex, const AActor* Target, bool bRequireSelectionWeight) const;
    bool TryRequestPatternAttackAtIndex(int32 PatternIndex, AActor* Target, bool bRequireSelectionWeight);
    bool TryRequestPatternAttack(AActor* Target);
	void EnsureAbilityEndedBinding();
	void HandleAbilityEnded(const FAbilityEndedData& EndedData);
	void FinishPatternAttackLifecycle();

	/**
	 * as.Monster.ChargeNeedsWalkableLine 이 1 일 때만 쓴다(기본 1). 직선 돌진 패턴인데 대상까지 걸을 수 있는 땅(몬스터 내비메시)이
	 * 직선으로 이어지지 않는가. 돌진은 내비메시가 끝나는 곳에서 멈추므로, 그런 돌진은 대상에게 닿지 못한다.
	 */
	bool IsChargeLineBlocked(const FASMonsterPatternEntry& Pattern, const AActor* Target) const;
	/** 위 판정을 잠깐 다시 쓴다(한 번의 AI 갱신에서 여러 곳이 같은 것을 묻는다). */
	mutable TWeakObjectPtr<const AActor> ChargeLineTarget;
	mutable double ChargeLineCheckTime = -1.0;
	mutable bool bChargeLineBlocked = false;

    double GetWorldTimeSeconds() const;
	float GetPatternSelectionWeight(const FASMonsterPatternEntry& Pattern) const;
	FASMonsterPatternBehavior PatternBehavior;
	mutable TWeakObjectPtr<UActorComponent> PatternPolicyComponent;
	mutable bool bPatternPolicyResolved = false;

    UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (ClampMin = "0.0", Units = "cm"))
    float AttackRange = 180.0f;

    UPROPERTY(EditDefaultsOnly, Category = "Combat", meta = (Categories = "Ability.Monster"))
    FGameplayTag AttackAbilityTag;

    /** 하나의 패턴 Ability가 끝난 뒤, 다음 일반 패턴까지 기다리는 공통 숨 고르기 시간. */
    UPROPERTY(EditDefaultsOnly, Category = "Combat|Pattern", meta = (ClampMin = "0.0", Units = "s"))
    float PostAttackRecovery = 0.4f;

    EASMonsterPatternSelectionPolicy PatternSelectionPolicy = EASMonsterPatternSelectionPolicy::WeightedRandom;

    struct FPatternRuntime
    {
       FGameplayAbilitySpecHandle AbilityHandle;
       double CooldownEndTime = 0.0;
    };

    TArray<FASMonsterPatternEntry> AttackPatterns;
    TArray<FPatternRuntime> PatternRuntime;
	FGameplayTag DebugLockedPatternId;
    TArray<FASMonsterAttackPattern> LegacyTelegraphPatterns;
    double NextAttackAllowedTime = 0.0;
    bool bWaitingForPatternAttackEnd = false;
	FGameplayAbilitySpecHandle ActivePatternAbilityHandle;
	FGameplayTag LastStartedPatternId;
	uint32 PatternStartSerial = 0;
	FDelegateHandle AbilityEndedHandle;
	TWeakObjectPtr<UASAbilitySystemComponent> BoundAbilitySystemComponent;

	/** TryActivateAbility 호출 범위 안에서만 유효하다. */
	TWeakObjectPtr<AActor> RequestedPatternTarget;

	/** StateTree leaf instance는 재진입 때 재생성되므로 전술 이동 이력은 Actor 소유 컴포넌트가 보관한다. */
	uint8 LastTacticalMoveMode = 0;
	int32 ConsecutiveTacticalMoveCount = 0;
	double NextTacticalDisengageAllowedTime = 0.0;

	/** CloseEscape 준비 상태는 GlobalTask가 갱신하고 선택기가 읽는다. */
	TWeakObjectPtr<AActor> ClosePressureTarget;
	double ClosePressureStartTime = 0.0;
	double NextCloseEscapeAllowedTime = 0.0;
	bool bClosePressureActive = false;
	bool bCloseEscapeReady = false;
	int32 CloseCounterPatternIndex = INDEX_NONE;
	bool bPatternFacingPreparationActive = false;

    // --- 장판 인디케이터 관리용 변수 ---
    UPROPERTY(Transient)
    TObjectPtr<class AASMonsterAttackIndicatorActor> CurrentTelegraphActor;
};
