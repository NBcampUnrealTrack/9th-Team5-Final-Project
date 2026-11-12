#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASUIAuthoringCommandlet.generated.h"
/** One-time designer migration. Existing authored assets are preserved on subsequent runs. */
UCLASS()
class UASUIAuthoringCommandlet : public UCommandlet
{
 GENERATED_BODY()
public:
 UASUIAuthoringCommandlet();
 virtual int32 Main(const FString& Params) override;
};
