#include "GAS/Characters/Enemies/Abilities/ASBossSpiderCaptureChargeAbility.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Components/ASMonsterCombatComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Characters/Enemies/Abilities/ASBossSpiderPresentationTags.h"

AActor* UASBossSpiderCaptureChargeAbility::ResolveChargeTarget() const
{
    const AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(GetOwnerCharacter());
    const UASMonsterCombatComponent* Combat = Monster ? Monster->GetCombatComponent() : nullptr;
    return Combat ? Combat->GetRequestedPatternTarget() : nullptr;
}

bool UASBossSpiderCaptureChargeAbility::IsChargeTargetValid(const AActor* Target) const
{
    if (!Super::IsChargeTargetValid(Target))
    {
        return false;
    }

    const IAbilitySystemInterface* AbilitySystemOwner = Cast<IAbilitySystemInterface>(Target);
    const UAbilitySystemComponent* AbilitySystemComponent = AbilitySystemOwner
        ? AbilitySystemOwner->GetAbilitySystemComponent()
        : nullptr;
    return AbilitySystemComponent
        && AbilitySystemComponent->HasMatchingGameplayTag(ASGameplayTags::State_WebBound);
}

FGameplayTag UASBossSpiderCaptureChargeAbility::GetWindupAudioTag() const
{
    return ASBossSpiderAudioTags::CaptureCharge_WindupVoice;
}

void UASBossSpiderCaptureChargeAbility::ExecuteChargeImpactPresentation(
    const FGameplayCueParameters& CueParameters)
{
    ExecutePresentationCue(ASBossSpiderPresentationTags::CaptureCharge_Impact, CueParameters);
    ExecutePresentationCue(ASBossSpiderPresentationTags::CaptureCharge_WebBreak, CueParameters);
}

