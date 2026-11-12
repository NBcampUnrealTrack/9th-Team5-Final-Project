#include "GAS/Characters/Enemies/Abilities/ASMonsterComboAbility.h"

#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameplayAbilitySpec.h"
#include "TimerManager.h"

UASMonsterComboAbility::UASMonsterComboAbility()
{
	FGameplayTagContainer AssetTagsToSet = GetAssetTags();
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack);
	AssetTagsToSet.AddTag(ASGameplayTags::Ability_Monster_Attack_Combo);
	SetAssetTags(AssetTagsToSet);
	ActivationBlockedTags.AddTag(ASGameplayTags::State_Monster_Attacking);
}

void UASMonsterComboAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	UGameplayAbility::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!HasSkillAuthority() || (ComboStages.IsEmpty() && ComboSteps.IsEmpty())
		|| !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		FinishCombo(true);
		return;
	}

	ActiveStepIndex = INDEX_NONE;
	ActiveStepAbilityTag = FGameplayTag();
	ActiveStep = FASMonsterComboStep();
	bHasPendingStepPayload = TriggerEventData != nullptr;
	PendingStepPayload = bHasPendingStepPayload ? *TriggerEventData : FGameplayEventData();
	StartNextStep();
}

void UASMonsterComboAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicatedEndAbility, bool bWasCancelled)
{
	StopWaitingForStep();
	CancelActiveStep();
	ActiveStepIndex = INDEX_NONE;
	ActiveStep = FASMonsterComboStep();
	PendingStepPayload = FGameplayEventData();
	bHasPendingStepPayload = false;

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicatedEndAbility, bWasCancelled);
}

void UASMonsterComboAbility::StartNextStep()
{
	if (!IsActive())
	{
		return;
	}

	++ActiveStepIndex;
	const int32 StepCount = ComboStages.IsEmpty() ? ComboSteps.Num() : ComboStages.Num();
	if (ActiveStepIndex >= StepCount)
	{
		FinishCombo(false);
		return;
	}

	FASMonsterComboStep Step;
	if (!ResolveStepForIndex(ActiveStepIndex, Step)
		|| !Step.AbilityTag.IsValid() || !Step.CompletionEventTag.IsValid())
	{
		FinishCombo(true);
		return;
	}

	ActiveStep = Step;
	ActiveStepAbilityTag = Step.AbilityTag;
	BeginWaitingForStep(Step);
	if (!CompletionEventTask)
	{
		FinishCombo(true);
		return;
	}

	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar)
	{
		FinishCombo(true);
		return;
	}

	Avatar->GetWorldTimerManager().SetTimer(
		StepTimeoutTimerHandle, this, &ThisClass::OnStepTimedOut, FMath::Max(0.01f, Step.Timeout), false);

	if (!ActivateStepWithPayload(Step))
	{
		FinishCombo(true);
	}
}

bool UASMonsterComboAbility::ResolveStepForIndex(const int32 StepIndex, FASMonsterComboStep& OutStep)
{
	if (ComboStages.IsEmpty())
	{
		if (!ComboSteps.IsValidIndex(StepIndex))
		{
			return false;
		}

		OutStep = ComboSteps[StepIndex];
		return true;
	}

	if (!ComboStages.IsValidIndex(StepIndex))
	{
		return false;
	}

	const FASMonsterComboStage& Stage = ComboStages[StepIndex];
	if (Stage.Variants.IsEmpty())
	{
		return false;
	}

	int32 SelectedVariantIndex = INDEX_NONE;
	if (Stage.SelectionMode == EASMonsterComboStageSelectionMode::Single)
	{
		if (Stage.Variants.Num() != 1)
		{
			return false;
		}
		SelectedVariantIndex = 0;
	}
	else
	{
		float TotalWeight = 0.0f;
		for (const FASMonsterComboVariant& Variant : Stage.Variants)
		{
			if (Variant.AbilityTag.IsValid() && Variant.CompletionEventTag.IsValid())
			{
				TotalWeight += FMath::Max(0.0f, Variant.Weight);
			}
		}

		if (TotalWeight <= 0.0f)
		{
			return false;
		}

		float Selection = FMath::FRandRange(0.0f, TotalWeight);
		for (int32 VariantIndex = 0; VariantIndex < Stage.Variants.Num(); ++VariantIndex)
		{
			const FASMonsterComboVariant& Variant = Stage.Variants[VariantIndex];
			if (!Variant.AbilityTag.IsValid() || !Variant.CompletionEventTag.IsValid())
			{
				continue;
			}

			Selection -= FMath::Max(0.0f, Variant.Weight);
			if (Selection <= 0.0f)
			{
				SelectedVariantIndex = VariantIndex;
				break;
			}
		}
	}

	if (!Stage.Variants.IsValidIndex(SelectedVariantIndex))
	{
		return false;
	}

	const FASMonsterComboVariant& SelectedVariant = Stage.Variants[SelectedVariantIndex];
	OutStep.AbilityTag = SelectedVariant.AbilityTag;
	OutStep.CompletionEventTag = SelectedVariant.CompletionEventTag;
	OutStep.TransitionDelay = Stage.TransitionDelay;
	OutStep.Timeout = SelectedVariant.Timeout;
	return true;
}

bool UASMonsterComboAbility::ActivateStepWithPayload(const FASMonsterComboStep& Step)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !CurrentActorInfo)
	{
		return false;
	}

	FGameplayTagContainer MatchingAbilityTags;
	MatchingAbilityTags.AddTag(Step.AbilityTag);
	TArray<FGameplayAbilitySpec*> MatchingSpecs;
	ASC->GetActivatableGameplayAbilitySpecsByAllMatchingTags(MatchingAbilityTags, MatchingSpecs, true);

	FGameplayAbilitySpec* ExactSpec = nullptr;
	for (FGameplayAbilitySpec* Spec : MatchingSpecs)
	{
		const UGameplayAbility* Ability = Spec ? (Spec->GetPrimaryInstance()
			? Spec->GetPrimaryInstance() : Spec->Ability.Get()) : nullptr;
		if (!Ability || !Ability->GetAssetTags().HasTagExact(Step.AbilityTag))
		{
			continue;
		}

		if (ExactSpec)
		{
			return false;
		}
		ExactSpec = Spec;
	}

	if (!ExactSpec)
	{
		return false;
	}

	FGameplayEventData ActivationPayload = bHasPendingStepPayload ? PendingStepPayload : FGameplayEventData();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	ActivationPayload.Instigator = Avatar;
	if (!IsValid(ActivationPayload.Target.Get()))
	{
		ActivationPayload.Target = Avatar;
	}

	return ASC->TriggerAbilityFromGameplayEvent(ExactSpec->Handle,
		const_cast<FGameplayAbilityActorInfo*>(CurrentActorInfo),
		Step.AbilityTag, &ActivationPayload, *ASC);
}

void UASMonsterComboAbility::BeginWaitingForStep(const FASMonsterComboStep& Step)
{
	StopWaitingForStep();

	CompletionEventTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this, Step.CompletionEventTag, nullptr, /*OnlyTriggerOnce*/ true, /*OnlyMatchExact*/ true);
	if (CompletionEventTask)
	{
		CompletionEventTask->EventReceived.AddDynamic(this, &ThisClass::OnStepCompleted);
		CompletionEventTask->ReadyForActivation();
	}
}

void UASMonsterComboAbility::StopWaitingForStep()
{
	if (CompletionEventTask)
	{
		CompletionEventTask->EndTask();
		CompletionEventTask = nullptr;
	}

	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		Avatar->GetWorldTimerManager().ClearTimer(StepTimeoutTimerHandle);
		Avatar->GetWorldTimerManager().ClearTimer(TransitionTimerHandle);
	}
}

void UASMonsterComboAbility::CancelActiveStep()
{
	if (!ActiveStepAbilityTag.IsValid())
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		FGameplayTagContainer ActiveAbilityTags;
		ActiveAbilityTags.AddTag(ActiveStepAbilityTag);
		ASC->CancelAbilities(&ActiveAbilityTags, nullptr, nullptr);
	}

	ActiveStepAbilityTag = FGameplayTag();
}

void UASMonsterComboAbility::OnStepCompleted(FGameplayEventData EventData)
{
	if (!IsActive() || !ActiveStep.CompletionEventTag.IsValid()
		|| EventData.EventTag != ActiveStep.CompletionEventTag
		|| EventData.Instigator != GetAvatarActorFromActorInfo())
	{
		return;
	}

	StopWaitingForStep();
	ActiveStepAbilityTag = FGameplayTag();
	PendingStepPayload = EventData;
	bHasPendingStepPayload = true;

	const float Delay = FMath::Max(KINDA_SMALL_NUMBER, ActiveStep.TransitionDelay);
	if (AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		Avatar->GetWorldTimerManager().SetTimer(
			TransitionTimerHandle, this, &ThisClass::StartNextStep, Delay, false);
	}
	else
	{
		FinishCombo(true);
	}
}

void UASMonsterComboAbility::OnStepTimedOut()
{
	FinishCombo(true);
}

void UASMonsterComboAbility::FinishCombo(const bool bWasCancelled)
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bWasCancelled);
	}
}
