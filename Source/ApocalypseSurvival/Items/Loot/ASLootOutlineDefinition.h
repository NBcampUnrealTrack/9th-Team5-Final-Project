#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASLootOutlineDefinition.generated.h"

class UMaterialInterface;

UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASLootOutlineDefinition : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Outline")
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY(EditAnywhere, Category = "Outline", meta = (ClampMin = "0.0", Units = "cm"))
	float Range = 2000.f;

	UPROPERTY(EditAnywhere, Category = "Outline", meta = (ClampMin = "0.01", Units = "s"))
	float RefreshInterval = 0.1f;
};
