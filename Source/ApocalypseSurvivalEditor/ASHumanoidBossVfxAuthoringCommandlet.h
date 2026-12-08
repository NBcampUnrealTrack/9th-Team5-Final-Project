#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASHumanoidBossVfxAuthoringCommandlet.generated.h"

UCLASS()
class UASHumanoidBossVfxAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASHumanoidBossVfxAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
