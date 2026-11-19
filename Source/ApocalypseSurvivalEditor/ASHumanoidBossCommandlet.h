#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASHumanoidBossCommandlet.generated.h"

UCLASS()
class UASHumanoidBossCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASHumanoidBossCommandlet();
	virtual int32 Main(const FString& Params) override;
};
