#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASMonsterAttackIndicatorSettings.generated.h"

class AASMonsterAttackIndicatorActor;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Monster Attack Indicators"))
class APOCALYPSESURVIVAL_API UASMonsterAttackIndicatorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Supplies materials for shapes that an indicator does not override in its own Blueprint. */
	UPROPERTY(Config, EditAnywhere, Category = "Defaults", meta = (AllowAbstract = "false"))
	TSoftClassPtr<AASMonsterAttackIndicatorActor> DefaultIndicatorClass;
};
