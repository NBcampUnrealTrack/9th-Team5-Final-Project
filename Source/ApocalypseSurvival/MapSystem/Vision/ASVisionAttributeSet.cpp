#include "MapSystem/Vision/ASVisionAttributeSet.h"

#include "Net/UnrealNetwork.h"

UASVisionAttributeSet::UASVisionAttributeSet()
{
	InitVisionRadiusMultiplier(1.0f);
}

void UASVisionAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UASVisionAttributeSet, VisionRadiusMultiplier, COND_None, REPNOTIFY_Always);
}

void UASVisionAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetVisionRadiusMultiplierAttribute())
	{
		NewValue = FMath::Clamp(NewValue, MinVisionRadiusMultiplier, MaxVisionRadiusMultiplier);
	}
}

void UASVisionAttributeSet::OnRep_VisionRadiusMultiplier(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASVisionAttributeSet, VisionRadiusMultiplier, OldValue);
}
