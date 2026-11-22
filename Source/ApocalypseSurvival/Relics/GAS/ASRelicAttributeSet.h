#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "ASRelicAttributeSet.generated.h"

/**
 * 유물 GE 가 올리는 공격 보정 어트리뷰트. 플레이어 PlayerState ASC 에만 붙는다.
 * RelicComponent 가 처음 유물을 장착할 때 ASC 에 추가한다(PlayerState 수정 불필요).
 *
 * 피해 계산(Actor: ASHealthAttributeSet, Mass: ASCombatTargetSubsystem/ASMassMonsterSubsystem)이
 * 공격자 ASC 의 이 값들을 읽어 배율을 만든다. 같은 종류의 보너스는 합산된다(GE Additive).
 *
 *   최종 배율 = (1 + DamageBonus + [스킬이면] SkillDamageBonus) × (1 + 거리 보너스)
 *   평타 강화타 = × (1 + FinisherDamageBonus)  (Relic.Buff.ThirdHit 태그가 있을 때만)
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UASRelicAttributeSet();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 모든 피해 증가율 (0.25 = +25%). 4·5·6·10번 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_DamageBonus, Category = "Attributes|Relic")
	FGameplayAttributeData DamageBonus;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, DamageBonus)

	/** 스킬 피해 증가율. 1번 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_SkillDamageBonus, Category = "Attributes|Relic")
	FGameplayAttributeData SkillDamageBonus;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, SkillDamageBonus)

	/** 평타 강화타 피해 증가율. 2번 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_FinisherDamageBonus, Category = "Attributes|Relic")
	FGameplayAttributeData FinisherDamageBonus;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, FinisherDamageBonus)

	/** 원거리 피해 증가율 / 기준 거리(cm). 8번 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_FarDamageBonus, Category = "Attributes|Relic")
	FGameplayAttributeData FarDamageBonus;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, FarDamageBonus)

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_FarDamageRange, Category = "Attributes|Relic")
	FGameplayAttributeData FarDamageRange;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, FarDamageRange)

	/** 근거리 피해 증가율 / 기준 거리(cm). 9번 */
	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_CloseDamageBonus, Category = "Attributes|Relic")
	FGameplayAttributeData CloseDamageBonus;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, CloseDamageBonus)

	UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_CloseDamageRange, Category = "Attributes|Relic")
	FGameplayAttributeData CloseDamageRange;
	ATTRIBUTE_ACCESSORS_BASIC(UASRelicAttributeSet, CloseDamageRange)

protected:
	UFUNCTION() void OnRep_DamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_SkillDamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_FinisherDamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_FarDamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_FarDamageRange(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_CloseDamageBonus(const FGameplayAttributeData& OldValue);
	UFUNCTION() void OnRep_CloseDamageRange(const FGameplayAttributeData& OldValue);
};
