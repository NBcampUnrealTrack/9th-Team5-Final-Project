#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASTeamHUDCommandlet.generated.h"

UCLASS()
class UASTeamHUDCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASTeamHUDCommandlet();
	virtual int32 Main(const FString& Params) override;
};
