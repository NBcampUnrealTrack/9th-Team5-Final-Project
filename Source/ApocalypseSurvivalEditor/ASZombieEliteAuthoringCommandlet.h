#pragma once

#include "Commandlets/Commandlet.h"
#include "ASZombieEliteAuthoringCommandlet.generated.h"

UCLASS()
class UASZombieEliteAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
