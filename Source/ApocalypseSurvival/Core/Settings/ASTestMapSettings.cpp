#include "Core/Settings/ASTestMapSettings.h"

UASTestMapSettings::UASTestMapSettings()
{
	PlayerMaxHealthByMap.Add(TEXT("L_BossHumanoid_Test"), 10000.0f);
}

bool UASTestMapSettings::FindPlayerMaxHealth(const FName MapName, float& OutMaxHealth) const
{
	if (const float* Found = PlayerMaxHealthByMap.Find(MapName))
	{
		OutMaxHealth = *Found;
		return true;
	}
	return false;
}
