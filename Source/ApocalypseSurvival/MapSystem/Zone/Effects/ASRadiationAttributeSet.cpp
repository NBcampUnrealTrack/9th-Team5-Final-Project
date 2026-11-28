#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"

#include "Net/UnrealNetwork.h"

UASRadiationAttributeSet::UASRadiationAttributeSet()
{
	InitRadiation(0.0f);
}

void UASRadiationAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UASRadiationAttributeSet, Radiation, COND_None, REPNOTIFY_Always);
}

void UASRadiationAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	// 주기 GE는 기본값을 바꾸므로 기본값도 범위 안에 둔다.
	if (Attribute == GetRadiationAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxRadiation);
	}
}

void UASRadiationAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetRadiationAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxRadiation);
	}
}

void UASRadiationAttributeSet::OnRep_Radiation(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASRadiationAttributeSet, Radiation, OldValue);
}
