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
};
