#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Skills/Melee/ASSkillMelee.h"
#include "ASSkillShockTime.generated.h"

class UAnimMontage;
class USoundBase;

/*
 * 강태오 E 쇼크타임: 최대 3번 다시 누를 수 있는 킥 연계 (매 킥마다 태오 주변 원형 범위 피해)
 * 1타 → RecastWindow 안에 다시 누르면 2타 → 또 누르면 3타. 킥 사이에는 자유롭게 이동·평타 가능
 * 쿨타임은 3타를 쓰거나, 다시 누르지 않고 RecastWindow가 지나면 그때 시작
 * 마나·스태미나는 킥마다 소모 (bChargeCostEveryKick 끄면 1타에만), 단계별 몽타주·피해 배율은 BP에서 설정
 * 판정은 부모(ASSkillMelee) 그대로: 몽타주의 Event.Skill.Hit 노티파이마다 원(Angle 360)·부채꼴 범위 1회
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASSkillShockTime : public UASSkillMelee
{
	GENERATED_BODY()

public:
	UASSkillShockTime();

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

	virtual void OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

	//커밋 성공 시 연계 단계 확정 (다음 입력 대기 해제)
	virtual void CommitExecute(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override;

	//쿨타임은 마지막 단계(또는 대기 시간 초과)에만
	virtual void ApplyCooldown(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

	//비용: 킥마다 (bChargeCostEveryKick 끄면 1타에만)
	virtual bool CheckCost(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ApplyCost(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

protected:
	//단계별 피해 = 부모 피해 × StageDamageScales[단계]
	virtual float CalculateDamage_Implementation() const override;

	//단계별 타격음 (StageHitSounds[단계], 비어 있으면 부모의 Hit Sound)
	virtual USoundBase* GetHitSound() const override;

	//툴팁 자리표시: {Stage1Damage} {Stage2Damage} {Stage3Damage}, {RecastWindow}
	virtual void AddTooltipArguments(FFormatNamedArguments& Args, const FASSkillStatsRow& Stats, float TotalDamage) const override;

	//단계별 몽타주 (0 = 1타). 비어 있는 단계는 부모의 AnimMontage 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime")
	TArray<TObjectPtr<UAnimMontage>> StageMontages;

	//단계별 타격음 (0 = 1타). 비어 있는 단계는 부모의 Hit Sound 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime")
	TArray<TObjectPtr<USoundBase>> StageHitSounds;

	//단계별 피해 배율 (개수 = 최대 단계 수)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime")
	TArray<float> StageDamageScales;

	//킥이 끝난 뒤 이 시간 안에 다시 누르면 다음 단계
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime", meta = (ClampMin = "0.1", Units = "s"))
	float RecastWindow = 2.0f;

	//킥마다 마나·스태미나 소모 (끄면 1타에만 소모하고 2·3타는 무료)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime")
	bool bChargeCostEveryKick = true;

	//다음 단계 입력 대기 중 붙는 태그 (스킬바 표시 등에 사용 가능, 로컬 태그)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Taeo|ShockTime")
	FGameplayTag ComboWindowTag;

private:
	int32 GetStageCount() const;
	bool IsLastStage(int32 Stage) const;

	//지금 누르면 몇 단계가 나가는지 (대기 중이 아니거나 시간이 지났으면 0)
	int32 GetPendingStage() const;

	//다음 단계 입력 대기 시작 / 끝
	void OpenComboWindow();
	void CloseComboWindow();

	//대기 시간 초과: 연계 종료 + 쿨타임 시작
	void OnComboWindowExpired();

	void SetComboWindowTag(bool bEnable);

	//이번 발동의 단계 (0 = 1타)
	int32 CurrentStage = 0;

	//대기 중인 다음 단계
	int32 NextStage = 0;
	bool bComboOpen = false;
	double ComboExpireTime = 0.0;
	FTimerHandle ComboWindowTimer;

	//이번 발동이 커밋됐는지 (커밋 전에 끝나면 단계가 진행되지 않음)
	bool bCommittedThisActivation = false;

	//대기 시간 초과로 쿨타임을 거는 중 (단계 검사 무시)
	mutable bool bForceCooldown = false;

	bool bComboWindowTagAdded = false;
};
