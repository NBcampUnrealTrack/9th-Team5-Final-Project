#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASOverheadHealthBarAuthoringCommandlet.generated.h"

UCLASS()
class UASOverheadHealthBarAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASOverheadHealthBarAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
