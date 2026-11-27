#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ASMassCrowdNavBakeTestProbe.generated.h"

class ANavigationData;

/** Connects the dynamic navigation delegate to the latent NavBake test. */
UCLASS()
class UASMassCrowdNavBakeTestProbe final : public UObject
{
	GENERATED_BODY()

public:
	TFunction<void(ANavigationData*)> OnGenerationFinished;

	UFUNCTION()
	void HandleGenerationFinished(ANavigationData* NavData)
	{
		if (OnGenerationFinished)
		{
			OnGenerationFinished(NavData);
		}
	}
};
