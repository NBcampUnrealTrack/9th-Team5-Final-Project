#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Engine/DeveloperSettings.h"
#include "ASLootSettings.generated.h"

class UASLootOutlineDefinition;
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Loot"))
class APOCALYPSESURVIVAL_API UASLootSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Appearance",
		meta = (AllowedClasses = "/Script/Engine.DataTable"))
	TSoftObjectPtr<UDataTable> RarityAppearanceTable;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance")
	TSoftObjectPtr<UASLootOutlineDefinition> OutlineDefinition;

	/** Maximum world-space side length of a dropped item's mesh bounds. Larger meshes shrink uniformly. */
	UPROPERTY(Config, EditAnywhere, Category = "Appearance|Dropped Items", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxDroppedItemDimension = 100.0f;
};
