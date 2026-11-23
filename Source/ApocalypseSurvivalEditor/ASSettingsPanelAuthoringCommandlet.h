#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASSettingsPanelAuthoringCommandlet.generated.h"

/**
 * 설정창(WBP_SettingsPanel)에 "화면 스크롤 속도" 줄을 넣는다. 이미 있으면 아무것도 바꾸지 않는다.
 * 효과음 줄의 글꼴·슬라이더 모양·간격을 그대로 복사해 우클릭 공격 줄 바로 아래에 둔다.
 * 실행: UnrealEditor-Cmd.exe <uproject> -run=ASSettingsPanelAuthoring -unattended -nullrhi
 */
UCLASS()
class UASSettingsPanelAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASSettingsPanelAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
