#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASRelicAuthoringCommandlet.generated.h"

/**
 * 유물 데이터 에셋 10종(DA_Relic_*)을 /Game/ApocalypseSurvival/Data/Relics 에 생성한다.
 * 이미 있는 에셋은 건드리지 않는다(디자이너 수정 보존). -Overwrite 를 주면 RelicId/이름/설명만 다시 쓴다.
 *
 * 실행 (에디터를 닫은 상태):
 *   UnrealEditor-Cmd.exe "<경로>\ApocalypseSurvival.uproject" -run=ASRelicAuthoring
 */
UCLASS()
class UASRelicAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASRelicAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
