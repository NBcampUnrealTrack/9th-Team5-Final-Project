#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ASLoadingDefinition.generated.h"

/** Map references remain soft; selecting this definition does not load either world. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASLoadingDefinition : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Maps")
	TSoftObjectPtr<UWorld> LoadingMap;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Maps")
	TSoftObjectPtr<UWorld> DefaultGameMap;
	/** Interval between retries of failed preloads. Retain the serialized property name for existing data assets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(DisplayName="Preload Retry Interval", ClampMin="1", Units="s"))
	float TimeoutSeconds = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float ReadyQuietSeconds = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float MinimumPreparationSeconds = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Loading", meta=(ClampMin="0.0", Units="s"))
	float MatchPawnWaitSeconds = 3.f;
};
