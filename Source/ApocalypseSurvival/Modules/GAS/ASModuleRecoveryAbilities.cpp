#include "Modules/GAS/ASModuleRecoveryAbilities.h"

#include "AbilitySystemComponent.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "NativeGameplayTags.h"
#include "TimerManager.h"

namespace
{
UE_DEFINE_GAMEPLAY_TAG_STATIC(HealthRecoveryTag, "Data.Module.Recovery.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(ManaRecoveryTag, "Data.Module.Recovery.Mana");

bool CanRecover(const UAbilitySystemComponent* ASC)
{
	if (!ASC || !ASC->IsOwnerActorAuthoritative() || !IsValid(ASC->GetAvatarActor())
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
		|| ASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) <= 0.0f) return false;
	const AASGameState* State = ASC->GetWorld()->GetGameState<AASGameState>();
	return !State || !State->IsGameEnded();
}

void ApplyRecovery(UAbilitySystemComponent* ASC, UObject* Source, float Health, float Mana)
{
	if (!CanRecover(ASC)) return;
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(Source);
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UASModuleRecoveryEffect::StaticClass(), 1.0f, Context);
	if (!Spec.IsValid()) return;
	Spec.Data->SetSetByCallerMagnitude(HealthRecoveryTag, Health);
	Spec.Data->SetSetByCallerMagnitude(ManaRecoveryTag, Mana);
	ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
}
}

UASModuleRecoveryEffect::UASModuleRecoveryEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	const auto AddRecovery = [this](FGameplayAttribute Attribute, FGameplayTag Tag)
	{
		FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat Magnitude;
		Magnitude.DataTag = Tag;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
	};
	AddRecovery(UASHealthAttributeSet::GetHealthAttribute(), HealthRecoveryTag);
	AddRecovery(UASPlayerAttributeSet::GetManaAttribute(), ManaRecoveryTag);
}

void UASModuleCombatCycleAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !ASC->IsOwnerActorAuthoritative() || !FMath::IsFinite(RecoveryInterval) || RecoveryInterval < 0.0f)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	NextRecoveryTime = 0.0;
	KillDelegate = ASC->GenericGameplayEventCallbacks.FindOrAdd(ASCombatEvents::EnemyKilled).AddUObject(this, &ThisClass::OnEnemyKilled);
}

void UASModuleCombatCycleAbility::OnEnemyKilled(const FGameplayEventData* Payload)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!CanRecover(ASC)) return;
	const double Now = GetWorld()->GetTimeSeconds();
	float CoreValue = 0.0f;
	if (Now < NextRecoveryTime || !GetModuleCoreValue(CoreValue) || CoreValue <= 0.0f) return;
	NextRecoveryTime = Now + RecoveryInterval;
	ApplyRecovery(ASC, this, 0.0f, CoreValue);
}

void UASModuleCombatCycleAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (auto* Callback = ASC->GenericGameplayEventCallbacks.Find(ASCombatEvents::EnemyKilled)) Callback->Remove(KillDelegate);
	}
	KillDelegate.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UASModuleEmergencyRepairAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || !ASC->IsOwnerActorAuthoritative()
		|| !FMath::IsFinite(TriggerHealthRatio) || TriggerHealthRatio < 0.0f || TriggerHealthRatio > 1.0f
		|| !FMath::IsFinite(RecoveryDuration) || RecoveryDuration <= 0.0f || RecoveryTickCount < 1
		|| !FMath::IsFinite(Cooldown) || Cooldown < 0.0f)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	NextRecoveryTime = 0.0;
	RemainingTicks = 0;
	HealthDelegate = ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute())
		.AddUObject(this, &ThisClass::OnHealthChanged);
}

void UASModuleEmergencyRepairAbility::OnHealthChanged(const FOnAttributeChangeData& Data)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!CanRecover(ASC))
	{
		GetWorld()->GetTimerManager().ClearTimer(RecoveryTimer);
		RemainingTicks = 0;
		return;
	}
	const float MaxHealth = ASC->GetNumericAttribute(UASHealthAttributeSet::GetMaxHealthAttribute());
	const float Threshold = MaxHealth * TriggerHealthRatio;
	const double Now = GetWorld()->GetTimeSeconds();
	float CoreValue = 0.0f;
	// Only a living downward crossing triggers this. Staying below the threshold does not retrigger.
	if (Data.OldValue <= Threshold || Data.NewValue > Threshold || Data.NewValue >= Data.OldValue
		|| Now < NextRecoveryTime || !GetModuleCoreValue(CoreValue) || CoreValue <= 0.0f) return;
	NextRecoveryTime = Now + Cooldown;
	RecoveryPerTick = MaxHealth * CoreValue / RecoveryTickCount;
	RemainingTicks = RecoveryTickCount;
	const float TickInterval = RecoveryDuration / RecoveryTickCount;
	GetWorld()->GetTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::RecoverHealth, TickInterval, true);
}

void UASModuleEmergencyRepairAbility::RecoverHealth()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!CanRecover(ASC) || RemainingTicks <= 0)
	{
		GetWorld()->GetTimerManager().ClearTimer(RecoveryTimer);
		RemainingTicks = 0;
		return;
	}
	--RemainingTicks;
	ApplyRecovery(ASC, this, RecoveryPerTick, 0.0f);
	if (RemainingTicks <= 0) GetWorld()->GetTimerManager().ClearTimer(RecoveryTimer);
}

void UASModuleEmergencyRepairAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RecoveryTimer);
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->GetGameplayAttributeValueChangeDelegate(UASHealthAttributeSet::GetHealthAttribute()).Remove(HealthDelegate);
	}
	HealthDelegate.Reset();
	RemainingTicks = 0;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
