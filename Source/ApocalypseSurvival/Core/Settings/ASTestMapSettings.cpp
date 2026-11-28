#include "Core/Settings/ASTestMapSettings.h"

UASTestMapSettings::UASTestMapSettings()
{
	PlayerMaxHealthByMap.Add(TEXT("L_BossHumanoid_Test"), 10000.0f);
	// 5일차가 대검 거인(BP_HumanoidBoss)이다. AASGameMode::BossClassOverrides 참고.
	BossNightStartDayByMap.Add(TEXT("L_BossHumanoid_Test"), 5);
}

bool UASTestMapSettings::FindBossNightStartDay(const FName MapName, int32& OutDay) const
{
	if (const int32* Found = BossNightStartDayByMap.Find(MapName))
	{
		OutDay = *Found;
		return true;
	}
	return false;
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
