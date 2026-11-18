#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASLobbyAuthoringCommandlet.generated.h"

/** Creates editable prototype assets once; subsequent runs preserve authored content. */
UCLASS()
class UASLobbyAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()
public:
	UASLobbyAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
