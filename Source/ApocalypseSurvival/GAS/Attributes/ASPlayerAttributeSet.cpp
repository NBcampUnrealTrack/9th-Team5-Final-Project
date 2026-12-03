#include "GAS/Attributes/ASPlayerAttributeSet.h"

#include "GameplayEffectExtension.h"
#include "Net/UnrealNetwork.h"

UASPlayerAttributeSet::UASPlayerAttributeSet()
{
	// 캐릭터별 데이터가 생기기 전까지 쓰는 임시 기본값이다.
	InitStamina(100.0f);
	InitMaxStamina(100.0f);
	InitMana(100.0f);
	InitMaxMana(100.0f);
	InitAttackSpeed(1.0f);
	InitLifesteal(0.0f);
	// 회복속도(초당). 기존 GE 고정값과 같은 회복량이 나오게 맞춘 값이다.
	// 스태미나는 빠른 회복 기준이고, 느린 회복(GE_StaminaRegen_Slow)은 이 값의 1/3이다.
	InitHealthRegen(0.0f);
	InitStaminaRegen(30.0f);
	InitManaRegen(1.0f);
}

void UASPlayerAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, Stamina, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, MaxStamina, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, Mana, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, MaxMana, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, AttackSpeed, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, Lifesteal, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, BasicSkillCooldownReduction, COND_OwnerOnly, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, HealthRegen, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, StaminaRegen, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASPlayerAttributeSet, ManaRegen, COND_None, REPNOTIFY_Always);
}

void UASPlayerAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	ClampAttribute(Attribute, NewValue);
}

void UASPlayerAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	// PreAttributeChange 는 현재값만 막는다. 즉발 효과는 기본값을 직접 바꾸므로
	// 여기서 기본값도 범위 안으로 맞춰야 한다.
	const FGameplayAttribute& Attribute = Data.EvaluatedData.Attribute;
	if (Attribute == GetStaminaAttribute())
	{
		SetStamina(FMath::Clamp(GetStamina(), 0.0f, GetMaxStamina()));
	}
	else if (Attribute == GetManaAttribute())
	{
		SetMana(FMath::Clamp(GetMana(), 0.0f, GetMaxMana()));
	}
}

void UASPlayerAttributeSet::ClampAttribute(const FGameplayAttribute& Attribute, float& NewValue) const
{
	if (Attribute == GetStaminaAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxStamina());
	}
	else if (Attribute == GetManaAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxMana());
	}
	else if (Attribute == GetAttackSpeedAttribute())
	{
		//둔화가 겹쳐도 0이 되면 안 됨 (공격 간격을 이 값으로 나눔)
		NewValue = FMath::Max(NewValue, 0.1f);
	}
	else if (Attribute == GetLifestealAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, 1.0f);
	}
	else if (Attribute == GetHealthRegenAttribute() || Attribute == GetStaminaRegenAttribute()
	|| Attribute == GetManaRegenAttribute())
	{
		// 회복속도가 음수가 되면 오히려 깎이므로 0 아래로 내려가지 않게 한다.
		NewValue = FMath::Max(NewValue, 0.0f);
	}
}

void UASPlayerAttributeSet::OnRep_Stamina(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, Stamina, OldValue);
}

void UASPlayerAttributeSet::OnRep_MaxStamina(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, MaxStamina, OldValue);
}

void UASPlayerAttributeSet::OnRep_Mana(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, Mana, OldValue);
}

void UASPlayerAttributeSet::OnRep_MaxMana(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, MaxMana, OldValue);
}

void UASPlayerAttributeSet::OnRep_AttackSpeed(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, AttackSpeed, OldValue);
}

void UASPlayerAttributeSet::OnRep_Lifesteal(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, Lifesteal, OldValue);
}

void UASPlayerAttributeSet::OnRep_BasicSkillCooldownReduction(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, BasicSkillCooldownReduction, OldValue);
}
void UASPlayerAttributeSet::OnRep_HealthRegen(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, HealthRegen, OldValue);
}

void UASPlayerAttributeSet::OnRep_StaminaRegen(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, StaminaRegen, OldValue);
}

void UASPlayerAttributeSet::OnRep_ManaRegen(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASPlayerAttributeSet, ManaRegen, OldValue);
}
