#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASTestMapSettings.generated.h"

/** 테스트 맵에서만 적용하는 플레이어 보정값이다. 맵 이름이 목록에 없으면 아무것도 바꾸지 않는다. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Test Map"))
class APOCALYPSESURVIVAL_API UASTestMapSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASTestMapSettings();

	/** 맵 이름(PIE 접두사 제외) → 플레이어 최대 체력. 해당 맵에서 시작할 때 최대·현재 체력을 이 값으로 맞춘다. */
	UPROPERTY(Config, EditAnywhere, Category = "Player", meta = (ClampMin = "1.0"))
	TMap<FName, float> PlayerMaxHealthByMap;

	/** 맵 이름에 해당하는 체력 보정값을 찾는다. 없으면 false. */
	bool FindPlayerMaxHealth(const FName MapName, float& OutMaxHealth) const;

	/** 테스트 보호 액터가 피격을 처리하고 체력 감소만 막도록 설정하는 맵 이름 목록이다. */
	UPROPERTY(Config, EditAnywhere, Category = "Player")
	TArray<FName> PlayerNoDamageMaps;

	/**
	 * 맵 이름(PIE 접두사 제외) → 시작할 보스 날짜. 해당 맵에서는 준비 시간이 끝나면 1일차 낮 대신
	 * 이 날짜의 밤으로 바로 들어가, 일반 게임과 같은 밤 보스 스폰·등장 연출·체력바 경로를 탄다.
	 * 날짜는 게임모드의 BossDays에 있어야 하며, 없으면 일반 1일차로 시작한다.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Boss", meta = (ClampMin = "1"))
	TMap<FName, int32> BossNightStartDayByMap;

	/** true면 BossNightStartDayByMap 맵에서 낮·밤 제한 시간을 멈춰, 보스전 도중 밤이 끝나지 않게 한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Boss")
	bool bPauseDayNightTimerOnBossNightMaps = true;

	/** 맵 이름에 해당하는 보스 날짜를 찾는다. 없으면 false. */
	bool FindBossNightStartDay(const FName MapName, int32& OutDay) const;
};
