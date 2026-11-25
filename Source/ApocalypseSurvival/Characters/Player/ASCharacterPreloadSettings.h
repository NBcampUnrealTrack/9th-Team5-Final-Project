#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASCharacterPreloadSettings.generated.h"

class UASCharacterRoster;

/** 게임 실행 직후 미리 불러 둘 캐릭터 목록. Project Settings > Game > Character Preload */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Character Preload"))
class APOCALYPSESURVIVAL_API UASCharacterPreloadSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** 이 로스터의 모든 캐릭터 외형을 게임 실행 직후 비동기로 불러 둔다. 로비 선택 화면과 같은 로스터를 지정한다. */
	UPROPERTY(Config, EditAnywhere, Category = "Preload")
	TSoftObjectPtr<UASCharacterRoster> CharacterRoster;
};