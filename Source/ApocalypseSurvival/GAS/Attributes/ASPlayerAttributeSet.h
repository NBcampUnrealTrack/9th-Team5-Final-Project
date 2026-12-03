#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "ASPlayerAttributeSet.generated.h"

/**
 * 플레이어만 갖는 어트리뷰트. 행동 자원과 기본공격 보정(공속, 피흡)이다.
 *
 * 몬스터에게는 붙이지 않는다. 몬스터의 공격은 쿨타임만으로 제한하고 자원을 쓰지 않는다.
 * 세트를 나눈 이유는 UASHealthAttributeSet 머리말에 있다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASPlayerAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UASPlayerAttributeSet();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 값이 실제로 바뀌기 직전에 불린다. 여기서 범위를 강제한다. */
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;

	/** GameplayEffect 실행 직후(서버 전용). 즉발 효과가 바꾼 기본값의 범위를 강제한다. */
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

	// ── 스태미나 ──────────────────────────────────────────

	/** 회피, 근접 공격, 물리 스킬이 소모한다. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Stamina, Category = "Attributes|Resource")
	FGameplayAttributeData Stamina;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, Stamina)

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxStamina, Category = "Attributes|Resource")
	FGameplayAttributeData MaxStamina;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, MaxStamina)

	// ── 마나 ──────────────────────────────────────────────

	/** 이능·마법 스킬이 소모한다. */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Mana, Category = "Attributes|Resource")
	FGameplayAttributeData Mana;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, Mana)

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxMana, Category = "Attributes|Resource")
	FGameplayAttributeData MaxMana;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, MaxMana)

	// ── 공격 ──────────────────────────────────────────────

	/** 기본공격 속도 배율 (1 = 기본, 1.3 = 30% 빠름). 기본공격 간격을 이 값으로 나눈다. GE에서 Add로 올리면 합산 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_AttackSpeed, Category = "Attributes|Attack")
	FGameplayAttributeData AttackSpeed;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, AttackSpeed)

	/** 기본공격 피흡 비율 (0 = 없음, 0.1 = 기본공격 피해의 10% 회복). UASLifestealAbility가 읽는다 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Lifesteal, Category = "Attributes|Attack")
	FGameplayAttributeData Lifesteal;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, Lifesteal)
	
	// ── 회복 ──────────────────────────────────────────────

	/** 초당 체력 회복량. GE_HealthRegen이 읽는다 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_HealthRegen, Category = "Attributes|Regen")
	FGameplayAttributeData HealthRegen;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, HealthRegen)

	/** 초당 스태미나 회복량. GE_StaminaRegen_Fast·Slow가 읽는다 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_StaminaRegen, Category = "Attributes|Regen")
	FGameplayAttributeData StaminaRegen;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, StaminaRegen)

	/** 초당 마나 회복량. GE_ManaRegen이 읽는다 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_ManaRegen, Category = "Attributes|Regen")
	FGameplayAttributeData ManaRegen;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, ManaRegen)

	UPROPERTY(ReplicatedUsing = OnRep_BasicSkillCooldownReduction)
	FGameplayAttributeData BasicSkillCooldownReduction;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, BasicSkillCooldownReduction)

	UPROPERTY()
	FGameplayAttributeData ReviveTimeReduction;
	ATTRIBUTE_ACCESSORS_BASIC(UASPlayerAttributeSet, ReviveTimeReduction)

protected:
	UFUNCTION()
	void OnRep_BasicSkillCooldownReduction(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_Stamina(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_MaxStamina(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_Mana(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_MaxMana(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_AttackSpeed(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_Lifesteal(const FGameplayAttributeData& OldValue);
	
	UFUNCTION()
	void OnRep_HealthRegen(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_StaminaRegen(const FGameplayAttributeData& OldValue);

	UFUNCTION()
	void OnRep_ManaRegen(const FGameplayAttributeData& OldValue);

private:
	/** 어트리뷰트 현재값을 허용 범위 안으로 맞춘다 (자원은 [0, 최대치], 공속은 최소 0.1, 피흡은 [0, 1], 회복속도는 0 이상). */
	void ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const;
};
