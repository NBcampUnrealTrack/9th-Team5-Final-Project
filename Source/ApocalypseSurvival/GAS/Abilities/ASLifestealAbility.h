#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "ASLifestealAbility.generated.h"

/*
 * 기본공격 피흡: 평타가 적중하면 (기본 피해 × 맞힌 수) × Lifesteal 만큼 체력 회복
 * 입력 없이 평타 적중 이벤트(Event.Hit.Dealt, InstigatorTags에 Attack.Basic)로 자동 발동, 서버에서만
 * 이벤트는 ASCombatTargetSubsystem이 평타 판정 1번당 1번 보냄 (Actor·Mass 몬스터 모두 포함)
 * 피흡 비율은 ASPlayerAttributeSet::Lifesteal (GE Modifier로 올림), 이 GA는 계산·적용만 함
 * 부여 방법: GE의 Grant Gameplay Abilities 컴포넌트 (예: GE_Taeo_Overclock - 버프 동안만 보유)
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASLifestealAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UASLifestealAbility();

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

protected:
	//이 공격 종류일 때만 회복 (비우면 모든 적중 이벤트)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Lifesteal")
	FGameplayTag RequiredAttackTag;
};
