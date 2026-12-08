#include "Core/Settings/ASBossHitFeelSettings.h"

bool UASBossHitFeelSettings::ShouldTrigger(const float Damage, const double Now, const double LastTriggerTime) const
{
	return bEnabled && Damage >= FMath::Max(0.0f, MinDamage)
		&& Now - LastTriggerTime >= FMath::Max(0.0f, MinTriggerInterval);
}

float UASBossHitFeelSettings::ResolveHitStopDuration(const bool bAttackingOrSuperArmor) const
{
	if (!bHitStopEnabled)
	{
		return 0.0f;
	}

	const float Duration = FMath::Max(0.0f, HitStopDuration);
	return bAttackingOrSuperArmor ? Duration * FMath::Clamp(AttackingHitStopScale, 0.0f, 1.0f) : Duration;
}

float UASBossHitFeelSettings::ResolveFlickerPlayRate(const bool bAttackingOrSuperArmor) const
{
	if (!bFlickerEnabled)
	{
		return 0.0f;
	}

	const float PlayRate = FMath::Max(0.0f, FlickerPlayRate);
	return bAttackingOrSuperArmor ? PlayRate * FMath::Clamp(AttackingFlickerScale, 0.0f, 1.0f) : PlayRate;
}

float UASBossHitFeelSettings::ResolveFlashIntensity(const bool bAttackingOrSuperArmor) const
{
	if (!bHitStopFlashEnabled)
	{
		return 0.0f;
	}

	const float Intensity = FMath::Max(0.0f, HitStopFlashIntensity);
	return bAttackingOrSuperArmor ? Intensity * FMath::Clamp(AttackingFlashScale, 0.0f, 1.0f) : Intensity;
}

int32 UASBossHitFeelSettings::PickFlickerEntry(const TArray<FASBossHitFlickerEntry>& Entries, const float Random01)
{
	float TotalWeight = 0.0f;
	int32 LastWeightedIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FASBossHitFlickerEntry& Entry = Entries[Index];
		if (!Entry.Montage.IsNull())
		{
			const float Weight = FMath::Max(0.0f, Entry.Weight);
			TotalWeight += Weight;
			if (Weight > 0.0f)
			{
				LastWeightedIndex = Index;
			}
		}
	}

	if (TotalWeight <= 0.0f)
	{
		return INDEX_NONE;
	}

	float TargetWeight = FMath::Clamp(Random01, 0.0f, 1.0f) * TotalWeight;
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FASBossHitFlickerEntry& Entry = Entries[Index];
		const float Weight = Entry.Montage.IsNull() ? 0.0f : FMath::Max(0.0f, Entry.Weight);
		if (Weight <= 0.0f)
		{
			continue;
		}

		if (TargetWeight < Weight)
		{
			return Index;
		}
		TargetWeight -= Weight;
	}

	return LastWeightedIndex;
}
