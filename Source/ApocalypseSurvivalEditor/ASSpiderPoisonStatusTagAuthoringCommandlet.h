#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASSpiderPoisonStatusTagAuthoringCommandlet.generated.h"

/** GE_SpiderPoison이 걸린 대상에게 Debuff.Poison 태그를 부여하도록 에셋을 갱신한다. */
UCLASS()
class UASSpiderPoisonStatusTagAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASSpiderPoisonStatusTagAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
