#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "ASAmbientAudioAuthoringCommandlet.generated.h"

/** Creates the ambient root SoundClass when it is missing. */
UCLASS()
class UASAmbientAudioAuthoringCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UASAmbientAudioAuthoringCommandlet();
	virtual int32 Main(const FString& Params) override;
};
