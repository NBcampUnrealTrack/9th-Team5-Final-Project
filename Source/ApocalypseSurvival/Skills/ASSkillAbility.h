#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "AITypes.h"
#include "AttributeSet.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Engine/TimerHandle.h"
#include "Skills/Indicator/ASSkillIndicatorTypes.h"
#include "Skills/Data/ASSkillData.h"
#include "ASSkillAbility.generated.h"

class AASSkillRangeIndicatorActor;
enum class EASSkillCastMode : uint8;
class ACharacter;
class UPathFollowingComponent;
class UAnimMontage;
class UGameplayEffect;
class UTexture2D;
class USoundBase;
class UFXSystemAsset;
class UASSkillData;
class UASSkillUpgradeComponent;
class UAbilitySystemComponent;

//스킬바 툴팁에 보여줄 내용 (마우스를 올린 순간의 공격력·강화 반영)
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASSkillTooltipData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	FText Name;

	//DA Description의 {Damage} 같은 자리표시를 현재 값으로 바꾼 설명
	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	FText Description;

	//예: "쿨타임 8초" (없으면 빈 칸)
	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	FText CooldownText;

	//예: "마나 10", "스태미나 20" (없으면 빈 칸)
	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	FText CostText;

	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	TObjectPtr<UTexture2D> Icon = nullptr;

	//SkillData가 있는 스킬인가 (없으면 툴팁을 띄우지 않음)
	UPROPERTY(BlueprintReadOnly, Category = "AS|Skill|Tooltip")
	bool bValid = false;
};

/*
 * Base for Skills
 */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASSkillAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UASSkillAbility();

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility,
		bool bWasCancelled) override;

	//다른 스킬이 효과를 내기 전(State.Skill.CastLock)이면 본인 입력 발동을 막음 (막힌 입력은 선입력으로 이어서 발동)
	virtual bool CanActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr,
		const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	//일반 시전 조준 중 같은 키를 다시 누르면 취소
	virtual void InputPressed(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override;

	//범위 표시 후 빠른 시전: 꾹 누르던 키를 떼면 조준 확정
	virtual void InputReleased(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override;

	//공격 대상이 될 수 있는지 (자신·아군 제외, ASC 보유)
	UE_DEPRECATED(5.8, "Build FASCombatTargetQuery and use UASCombatTargetSubsystem instead.")
	static bool IsValidSkillTarget(const AActor* Target, const AActor* Instigator, bool bCanHitPlayers);

	//원 범위 안의 공격 대상
	UE_DEPRECATED(5.8, "Build FASCombatTargetQuery and use UASCombatTargetSubsystem::FindActorTargets instead.")
	static TArray<AActor*> FindSkillTargets(const UWorld* World, const FVector& Center, float Radius, const AActor* Instigator, bool bCanHitPlayers);

	//데미지 스펙을 대상에게 적용 (서버에서 호출)
	UE_DEPRECATED(5.8, "Use UASCombatTargetSubsystem::ResolveAndApply instead.")
	static void ApplyDamageSpecToTarget(const FGameplayEffectSpecHandle& DamageSpec, AActor* Target);
	
	//스킬 아이콘 반환 (SkillData 아이콘 우선)
	UTexture2D* GetSkillIcon() const;

	UASSkillData* GetSkillData() const { return SkillData; }

	//적중 피드백 (ASSkillFX::PlayHitFeedback에서 피해 Spec의 스킬 인스턴스로 찾아 씀). 단계별로 바꾸려면 자식에서 오버라이드
	virtual USoundBase* GetHitSound() const;
	float GetHitSoundVolume() const { return HitSoundVolume; }
	virtual UFXSystemAsset* GetHitFX() const;
	float GetHitFXScale() const { return HitFXScale; }

	//데미지 계산에 쓰는 공격력 속성 (강화 UI 미리보기에서 사용)
	const FGameplayAttribute& GetAttackPowerAttribute() const { return AttackPowerAttribute; }

	//스킬바 툴팁 내용. CDO에서도 호출 가능 (공격력·강화는 ASC에서 읽음)
	//DA Description에 {Damage} {Cooldown} {AreaRadius} 같은 자리표시를 쓰면 현재 값으로 바뀜
	FASSkillTooltipData BuildTooltipData(const UAbilitySystemComponent* ASC) const;

	/** Allows other cursor-targeted abilities to share this character's configured indicator visuals. */
	TSubclassOf<AASSkillRangeIndicatorActor> GetRangeIndicatorClass() const { return RangeIndicatorClass; }

	//SkillData의 DT 행 + 고른 강화 수치 (없으면 nullptr, 몬스터 등은 BP 값 사용)
	//강화가 있으면 원본 복사본(UpgradedStatsCache)을 돌려줌. DT 원본은 수정하지 않음
	const FASSkillStatsRow* FindSkillStats() const;

	//이 플레이어의 스킬 강화 컴포넌트 (PlayerState에 있음, 몬스터 등은 nullptr)
	const UASSkillUpgradeComponent* FindSkillUpgradeComponent() const;

	//강화 태그를 골랐는가 (동작이 바뀌는 강화 분기용)
	UFUNCTION(BlueprintPure, Category = "AS|Skill|Upgrade")
	bool HasSkillUpgrade(FGameplayTag UpgradeTag) const;

	//DT에 없는 스킬 전용 값에 강화 적용 (예: SpreadCount). 강화가 없으면 BaseValue 그대로
	UFUNCTION(BlueprintPure, Category = "AS|Skill|Upgrade")
	float GetUpgradedValue(FName StatName, float BaseValue) const;

	//쿨타임: 시간은 DT의 Cooldown, 태그는 DA의 CooldownTag를 쿨타임 GE에 넣어서 적용 (SkillData 없으면 GE 그대로)
	virtual void ApplyCooldown(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

	//쿨타임 태그: DA의 CooldownTag가 있으면 그것만 (재사용 막기·스킬바 표시가 이 태그를 봄)
	virtual const FGameplayTagContainer* GetCooldownTags() const override;

	//쿨타임 확인: 치트(Cheat.Skill.NoCooldown)가 켜져 있으면 항상 통과
	virtual bool CheckCooldown(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	//마나 확인: DT의 ManaCost가 있으면 현재 마나와 직접 비교
	virtual bool CheckCost(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	//마나 소모: DT의 ManaCost를 코스트 GE에 SetByCaller(Data.ManaCost)로 넣어서 적용
	virtual void ApplyCost(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;
	
protected:
	//DT 행 값을 이 인스턴스의 수치에 덮어씀 (발동 시마다 호출, 자식은 자기 수치를 추가로 덮어씀)
	virtual void ApplySkillStats(const FASSkillStatsRow& Stats);

	//자식 스킬 전용 툴팁 자리표시 추가 (예: 쇼크타임 {Stage3Damage}). TotalDamage = 기본 피해 + 공격력 반영
	virtual void AddTooltipArguments(FFormatNamedArguments& Args, const FASSkillStatsRow& Stats, float TotalDamage) const {}

	//툴팁 숫자 표시 (소수 한 자리까지, 쉼표 없음)
	static FText FormatTooltipNumber(float Value);

	//스킬 효과. 타격 타이밍마다 호출
	UFUNCTION(BlueprintNativeEvent, Category = "AS|Skill")
	void OnSkillEffect();

	//BaseDamage + 공격력 × AttackPowerScale
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "AS|Skill|Damage")
	float CalculateDamage() const;

	//조준 방향 (기본: 캐릭터 정면)
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "AS|Skill")
	FVector GetAimDirection() const;

	//위치형: 시전 순간 확정된 목표 지점 (그 외: 시전자 위치)
	UFUNCTION(BlueprintPure, Category = "AS|Skill")
	FVector GetTargetLocation() const;

	//인디케이터에 넘길 범위 정보 (자식 클래스가 모양·크기 채움)
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "AS|Skill|Indicator")
	FASSkillIndicatorSettings GetIndicatorSettings() const;

	//스킬을 쓴 캐릭터 (Avatar)
	UFUNCTION(BlueprintPure, Category = "AS|Skill")
	ACharacter* GetOwnerCharacter() const;

	//범위 안의 공격 대상
	UFUNCTION(BlueprintCallable, Category = "AS|Skill|Target", meta = (DeprecatedFunction, DeprecationMessage = "Build FASCombatTargetQuery and use UASCombatTargetSubsystem instead."))
	TArray<AActor*> FindTargetsInRadius(const FVector& Center, float Radius) const;

	//데미지 스펙 생성 (투사체·범위 액터에 넘길 때 사용)
	UFUNCTION(BlueprintCallable, Category = "AS|Skill|Damage")
	FGameplayEffectSpecHandle MakeDamageSpec() const;

	//데미지 적용 (서버 전용)
	UFUNCTION(BlueprintCallable, Category = "AS|Skill|Damage", meta = (DeprecatedFunction, DeprecationMessage = "Use UASCombatTargetSubsystem::ResolveAndApply instead."))
	void ApplySkillDamage(AActor* Target);

	//서버인지
	bool HasSkillAuthority() const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Animation")
	TObjectPtr<UAnimMontage> AnimMontage;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Animation", meta = (ClampMin = "0.01"))
	float MontagePlayRate = 1.0f;

	//타격 타이밍 이벤트 (비우면 시작 즉시 발동)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Animation", meta = (Categories = "Event"))
	FGameplayTag HitEventTag;

	//스태미나를 쓴 뒤 회복 지연 GE (GE_StaminaRegen_Delay, 기본 공격과 같은 규칙 - 끝나면 회복 시작)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Cost")
	TSubclassOf<UGameplayEffect> StaminaRegenDelayEffect;

	//Health Add, SetByCaller(Data.Damage)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Damage")
	TSubclassOf<UGameplayEffect> DamageEffectClass;

	/** 이 스킬의 명중이 대상에게 전달하는 경직 프리셋. 지속 피해 스킬의 기본값은 None이다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Impact")
	EASImpactPreset ImpactPreset = EASImpactPreset::None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 50.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Damage", meta = (ClampMin = "0.0"))
	float AttackPowerScale = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Damage")
	FGameplayAttribute AttackPowerAttribute;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Target")
	bool bCanHitPlayers = false;

	//마우스 커서로 조준 (클라이언트가 조준을 서버로 전송)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim")
	bool bAimAtCursor = true;

	//조준 방식 (방향 / 위치 / 시전자 중심)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim")
	EASSkillTargetingType TargetingType = EASSkillTargetingType::Direction;

	//위치형 최대 사거리 (커서가 밖이면 사거리 끝에 시전)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxCastRange = 800.0f;

	//위치형: 커서 근처의 Actor 적(엘리트·보스)에게 목표 지점이 달라붙음 (Mass는 대상 아님)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim")
	bool bSnapToActorTarget = false;

	//커서에서 이 거리 안의 Actor 적에게 달라붙음
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim", meta = (ClampMin = "0.0", Units = "cm", EditCondition = "bSnapToActorTarget"))
	float SnapRadius = 150.0f;

	//범위 표시 사용 (끄면 시전 방식 설정과 상관없이 누르는 즉시 시전)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator")
	bool bShowRangeIndicator = true;

	//걸어가서 시전할 때 이 시간 안에 사거리에 못 들어가면 취소
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim", meta = (ClampMin = "0.5", Units = "s"))
	float WalkToCastTimeout = 5.0f;

	//범위 표시 액터 (머티리얼을 지정한 BP 자식)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Indicator", meta = (EditCondition = "bShowRangeIndicator"))
	TSubclassOf<AASSkillRangeIndicatorActor> RangeIndicatorClass;

	//시전 시 캐릭터를 조준 방향으로 회전
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Aim")
	bool bFaceAimDirection = true;

	//시전(몽타주 재생) 중 제자리에 멈춤. 조준 중에는 이동 가능, 시전이 시작되면 멈추고 스킬이 끝나면 다시 걸음
	//대시처럼 스킬이 직접 캐릭터를 움직이는 경우는 끄기
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Animation")
	bool bStopMovementWhileCasting = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Debug")
	bool bDrawDebug = false;

	//bDrawDebug + 패키징 빌드에서는 꺼짐 (디버그 선은 이걸로 확인)
	bool ShouldDrawDebug() const;

	//스킬 아이콘 (SkillData에 아이콘이 있으면 그쪽 사용)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Icon")
	TObjectPtr<UTexture2D> SkillIcon;

	//적이 맞았을 때 모든 화면에서 재생할 타격음 (비우면 없음). 판정 1번당 1번, 위치는 판정 지점
	//시전음·휘두름 소리는 몽타주에 AS Play Skill Sound 노티파이로 넣기
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Sound")
	TObjectPtr<USoundBase> HitSound;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Sound", meta = (ClampMin = "0.01"))
	float HitSoundVolume = 1.0f;

	//적이 맞았을 때 모든 화면에서 터뜨릴 이펙트 (Niagara·Cascade, 비우면 없음). 판정 1번당 1번, 위치는 판정 지점
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|FX")
	TObjectPtr<UFXSystemAsset> HitFX;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|FX", meta = (ClampMin = "0.01"))
	float HitFXScale = 1.0f;

	//스킬 데이터 (DA_Skill_*). 지정하면 수치는 DT 행 값이 BP 값보다 우선, 비우면 BP 값 그대로
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Data")
	TObjectPtr<UASSkillData> SkillData;
	
	UFUNCTION()
	virtual void OnMontageCompleted();

	UFUNCTION()
	virtual void OnMontageInterrupted();
	
	//스킬 종료(자식 클래스가 직접 끝낼 때 호출)
	void FinishSkill(bool bWasCancelled);
	
	//true면 몽타주 자동으로 끝내지 않음 (자식이 직접 FinishSkill 호출)
	bool bEndAbilityManually = false;

private:
	//FindSkillStats가 강화 적용 결과를 담아 두는 복사본
	mutable FASSkillStatsRow UpgradedStatsCache;

	UFUNCTION()
	void HandleHitEvent(FGameplayEventData Payload);

	//시전 중 이동 막기 시작·해제
	void BeginCastMovementLock();
	void EndCastMovementLock();
	bool bCastMovementLocked = false;

	//시전 순간의 조준 방향 계산 (커서는 본인 클라이언트·호스트에서만 읽힘)
	FVector ComputeAimDirection() const;

	//조준 방향과 목표 지점 계산 (위치형은 사거리 안으로 제한)
	void ComputeAim(FVector& OutAimDirection, FVector& OutTargetLocation) const;

	//받은 목표 지점을 조준 방식에 맞게 보정 (서버 검증용)
	FVector ResolveAimLocation(const FVector& DesiredLocation) const;

	//조준이 정해진 뒤 실제 스킬 진행 (회전, 몽타주, 효과)
	void StartSkill(const FVector& AimDirection, const FVector& TargetLocation);

	//범위 표시 조준을 쓰는 상황인지 (본인 화면의 플레이어, 빠른 시전 모드가 아님)
	bool ShouldUseRangeIndicator() const;

	//현재 시전 방식 (설정이 없으면 일반 시전)
	EASSkillCastMode GetCastMode() const;

	//조준 시작: 인디케이터 생성 후 시전 방식에 따라 키 떼기 또는 좌클릭 대기
	void BeginTargeting();

	//조준 확정 (키 떼기 / 좌클릭): 사거리 밖이면 걸어가기, 아니면 바로 시전
	void ConfirmTargeting();

	//일반 시전 좌클릭 확정 신호 (ASC의 LocalInputConfirm, 다이나믹 델리게이트라 UFUNCTION)
	UFUNCTION()
	void OnLocalInputConfirm();

	//조준 입력 정리 (조준 태그·확정 대기 해제)
	void StopTargetingInput();

	//비용·쿨타임 차감, 서버 전송, 스킬 시작
	void CastAtTarget(const FVector& AimDirection, const FVector& TargetLocation);

	//걸어가서 시전 설정이 켜져 있는지 (본인 화면 기준)
	bool ShouldWalkToCast() const;

	//bSnapToActorTarget이면 커서 근처 Actor 적 위치로 바꿔서 반환 (없거나 사거리 밖이면 그대로)
	FVector ApplyActorSnap(const FVector& CursorLocation) const;

	//위치형에서 커서가 사거리 밖이고 걸어가기 모드면 목표 지점 반환
	bool GetOutOfRangeWalkTarget(FVector& OutTargetLocation) const;

	//목표 지점으로 이동 시작, 사거리에 들어오면 시전
	void BeginWalkToCast(const FVector& InTargetLocation);

	//조준·걸어가기 중 감시 시작 (이동 명령 번호 기록, 다른 스킬 감지, 타이머)
	void StartPendingWatch();

	//감시 정리 (타이머·델리게이트 해제)
	void StopPendingWatch();

	//조준 중 우클릭 이동, 걷는 중 도착·취소 조건 확인 (타이머)
	void UpdatePendingCast();

	//조준·걸어가기 취소 후 스킬 종료
	void CancelPendingCast();

	//조준·걸어가기 중 다른 어빌리티가 발동되면 취소
	void OnOtherAbilityActivated(UGameplayAbility* ActivatedAbility);

	//조준·걸어가기 중 다른 스킬이 막혀서 실패하면 취소 후 그 스킬을 다시 발동
	void OnOtherAbilityFailed(const UGameplayAbility* FailedAbility, const FGameplayTagContainer& FailureTags);

	void DestroyRangeIndicator();

	//서버에서 도는 원격 플레이어의 커서 조준 스킬인지 (클라이언트가 보낸 조준을 기다려야 함)
	bool ShouldWaitForClientAim() const;

	//클라이언트: 조준 방향·목표 지점을 서버로 전송
	void SendAimToServer(const FVector& AimDirection, const FVector& TargetLocation);

	//서버: 클라이언트가 보낸 조준을 기다림
	void WaitForClientAim();

	void OnClientAimReceived(const FGameplayAbilityTargetDataHandle& Data, FGameplayTag ApplicationTag);
	void OnClientAimCancelled();

	//시전 순간에 저장한 조준 (타격 때 사용)
	FVector CachedAimDirection = FVector::ForwardVector;
	FVector CachedTargetLocation = FVector::ZeroVector;
	bool bHasCachedAim = false;

	//조준 중 (범위 표시)
	bool bIsTargeting = false;

	//true = 키를 떼면 확정, false = 좌클릭으로 확정 (일반 시전)
	bool bConfirmOnRelease = true;

	//일반 시전 조준 태그를 붙였는지
	bool bAddedTargetingTag = false;

	//좌클릭 확정 신호를 구독 중인지
	bool bBoundLocalConfirm = false;

	//사거리 밖을 지정해서 걸어가는 중
	bool bIsWalkingToCast = false;
	FVector WalkTargetLocation = FVector::ZeroVector;
	float WalkStartTime = 0.0f;

	//조준·걸어가기 감시 (이동 요청 번호가 바뀌면 다른 이동 명령이 들어온 것)
	FTimerHandle PendingWatchTimerHandle;
	TWeakObjectPtr<UPathFollowingComponent> WatchedPathFollowing;
	FAIRequestID WatchedMoveRequestId;

	FDelegateHandle OtherAbilityActivatedHandle;
	FDelegateHandle OtherAbilityFailedHandle;

	UPROPERTY(Transient)
	TObjectPtr<AASSkillRangeIndicatorActor> RangeIndicator;

	//GetCooldownTags 반환용
	mutable FGameplayTagContainer CooldownTagsCache;

	//AnimNotify 누락 경고용
	bool bWaitingForHitEvent = false;
	bool bHitEventReceived = false;

	//커밋 후 효과가 나가기 전까지 다른 스킬이 끊지 못하게 잠금 (State.Skill.CastLock)
	void AcquireCastLock();
	//잠금 해제. bFireBufferedSkill이면 잠금 중에 눌린 스킬을 다음 틱에 발동
	void ReleaseCastLock(bool bFireBufferedSkill);
	//잠금 중 본인 입력으로 막힌 스킬을 선입력으로 기록 (가장 마지막 입력 하나)
	void OnSkillBlockedDuringCastLock(const UGameplayAbility* FailedAbility, const FGameplayTagContainer& FailureTags);
	//새 스킬이 몽타주를 틀기 전, 아직 효과를 못 낸 다른 스킬의 효과를 먼저 냄 (서버의 원격 플레이어처럼 잠금이 없는 경우 대비)
	void ResolveOtherSkillsBeforeCast();
	void ResolvePendingHitBeforeInterrupt();

	bool bHoldingCastLock = false;
	FDelegateHandle CastLockBlockedHandle;
	FGameplayAbilitySpecHandle BufferedSkillHandle;
	//일반 시전: 선입력된 스킬 뒤에 좌클릭도 눌렀으면 발동하자마자 조준 확정
	bool bBufferedConfirm = false;

	//선입력이 있는 동안 State.Targeting을 붙여 좌클릭=확정, 우클릭 이동·A·상호작용=취소 흐름을 그대로 받음
	void BeginBufferTargeting();
	void ClearBufferTargeting();
	UFUNCTION()
	void OnBufferedSkillConfirm();
	UFUNCTION()
	void OnBufferedSkillCancel();
	bool bAddedBufferTargetingTag = false;
	bool bBoundBufferConfirm = false;
	bool bBoundBufferCancel = false;
};
