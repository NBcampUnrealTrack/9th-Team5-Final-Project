#include "Relics/GAS/ASRelicAttributeSet.h"

#include "Net/UnrealNetwork.h"

UASRelicAttributeSet::UASRelicAttributeSet()
{
	InitDamageBonus(0.0f);
	InitSkillDamageBonus(0.0f);
	InitFinisherDamageBonus(0.0f);
	InitFarDamageBonus(0.0f);
	InitFarDamageRange(0.0f);
	InitCloseDamageBonus(0.0f);
	InitCloseDamageRange(0.0f);
}

void UASRelicAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 판정은 서버에서만 한다. 본인 UI 표시용으로 소유자에게만 복제한다.
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, DamageBonus, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, SkillDamageBonus, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, FinisherDamageBonus, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, FarDamageBonus, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, FarDamageRange, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, CloseDamageBonus, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASRelicAttributeSet, CloseDamageRange, COND_OwnerOnly, REPNOTIFY_Always);
}

void UASRelicAttributeSet::OnRep_DamageBonus(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, DamageBonus, OldValue); }
void UASRelicAttributeSet::OnRep_SkillDamageBonus(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, SkillDamageBonus, OldValue); }
void UASRelicAttributeSet::OnRep_FinisherDamageBonus(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, FinisherDamageBonus, OldValue); }
void UASRelicAttributeSet::OnRep_FarDamageBonus(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, FarDamageBonus, OldValue); }
void UASRelicAttributeSet::OnRep_FarDamageRange(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, FarDamageRange, OldValue); }
void UASRelicAttributeSet::OnRep_CloseDamageBonus(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, CloseDamageBonus, OldValue); }
void UASRelicAttributeSet::OnRep_CloseDamageRange(const FGameplayAttributeData& OldValue) { GAMEPLAYATTRIBUTE_REPNOTIFY(UASRelicAttributeSet, CloseDamageRange, OldValue); }
