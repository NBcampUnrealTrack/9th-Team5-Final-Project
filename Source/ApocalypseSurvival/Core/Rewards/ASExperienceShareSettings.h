#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASExperienceShareSettings.generated.h"

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Experience Share"))
class APOCALYPSESURVIVAL_API UASExperienceShareSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASExperienceShareSettings();

	/** Per-recipient percentage by recipient count. Index zero is one recipient; the last value extends to larger groups. */
	UPROPERTY(Config, EditAnywhere, Category = "Experience Share",
		meta = (ClampMin = "0", ClampMax = "100", ToolTip = "Per-recipient percentage by recipient count. Index zero is one recipient; the last value extends to larger groups. An empty array uses 100 percent."))
	TArray<int32> SharePercentByRecipientCount;

	/** Radius around a monster's death location for nearby experience recipients. */
	UPROPERTY(Config, EditAnywhere, Category = "Experience Share",
		meta = (ClampMin = "0", Units = "cm", ToolTip = "Radius around a monster's death location for nearby experience recipients."))
	float KillLocationShareRadius;

	/** Radius around the killer for nearby experience recipients. */
	UPROPERTY(Config, EditAnywhere, Category = "Experience Share",
		meta = (ClampMin = "0", Units = "cm", ToolTip = "Radius around the killer for nearby experience recipients."))
	float KillerShareRadius;
};
