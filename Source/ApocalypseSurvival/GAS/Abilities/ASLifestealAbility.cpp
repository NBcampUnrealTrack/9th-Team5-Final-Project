#include "GAS/Abilities/ASLifestealAbility.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "GAS/Effects/ASHealGameplayEffect.h"
#include "Skills/ASSkillTags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASLifestealAbility)

UASLifestealAbility::UASLifestealAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	//피해 판정과 체력 변경은 서버에서만
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	//평타 적중 이벤트를 받으면 자동 발동
	FAbilityTriggerData Trigger;
	Trigger.TriggerTag = ASGameplayTags::Event_Hit_Dealt;
	Trigger.TriggerSource = EGameplayAbilityTriggerSource::GameplayEvent;
	AbilityTriggers.Add(Trigger);

	//쓰러졌거나 죽은 상태에서는 회복하지 않음
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Downed);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Dead);

	RequiredAttackTag = ASGameplayTags::Attack_Basic;
}

void UASLifestealAbility::ActivateAbility(
	const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	bool bHealed = false;

	if (ASC && TriggerEventData)
	{
		//평타만
		const bool bAttackMatches = !RequiredAttackTag.IsValid()
			|| TriggerEventData->InstigatorTags.HasTag(RequiredAttackTag);

		//회복량 = 이벤트 피해량(기본 피해 × 맞힌 수) × 피흡 비율
		bool bFound = false;
		const float Lifesteal = ASC->GetGameplayAttributeValue(UASPlayerAttributeSet::GetLifestealAttribute(), bFound);
		const float HealAmount = bFound ? TriggerEventData->EventMagnitude * Lifesteal : 0.0f;

		if (bAttackMatches && HealAmount > 0.0f)
		{
			FGameplayEffectSpecHandle SpecHandle = MakeOutgoingGameplayEffectSpec(
				Handle, ActorInfo, ActivationInfo, UASHealGameplayEffect::StaticClass(), GetAbilityLevel(Handle, ActorInfo));
			if (SpecHandle.IsValid())
			{
				SpecHandle.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Heal, HealAmount);
				ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, SpecHandle);
				bHealed = true;
			}
		}
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, !bHealed);
}
