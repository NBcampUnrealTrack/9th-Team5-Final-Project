#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "ASSkillPreloadSettings.generated.h"

/*
 * 스킬 프리로드 설정 (프로젝트 세팅 > Game > Skill Preload)
 * 대상 캐릭터 목록은 Frontend 설정의 CharacterRoster를 그대로 사용
 */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Skill Preload"))
class APOCALYPSESURVIVAL_API UASSkillPreloadSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	//프로퍼티로 못 찾는 큐(코드나 BP 노드에서 태그를 직접 넣어 실행하는 큐)의 루트. 하위 큐 전부 로드 (예: GameplayCue.Taeo)
	UPROPERTY(Config, EditAnywhere, Category="Preload", meta=(Categories="GameplayCue"))
	TArray<FGameplayTag> ExtraCueRoots;

	//로딩 화면을 이 시간 이상 붙잡지 않음. 넘으면 경고 후 로딩 화면은 풀고 로드는 뒤에서 계속
	UPROPERTY(Config, EditAnywhere, Category="Preload", meta=(ClampMin="1.0", Units="s"))
	float LoadingScreenTimeout = 30.0f;
};
