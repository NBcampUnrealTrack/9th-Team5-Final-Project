#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASGraphicsPresetSettings.generated.h"

USTRUCT(BlueprintType)
struct FASGraphicsPreset
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category="Preset")
	FText DisplayName;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 Shadow = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 Texture = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 Effects = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 AntiAliasing = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 GlobalIllumination = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="3"))
	int32 Reflection = 0;

	FASGraphicsPreset() = default;
	FASGraphicsPreset(const FText& InDisplayName, const int32 Level)
		: DisplayName(InDisplayName), Shadow(Level), Texture(Level), Effects(Level), AntiAliasing(Level), GlobalIllumination(Level), Reflection(Level)
	{
	}
};

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Graphics Presets"))
class APOCALYPSESURVIVAL_API UASGraphicsPresetSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxPlayerQualityLevel = 3;

	UPROPERTY(Config, EditAnywhere, Category="Presets", meta=(TitleProperty="DisplayName"))
	TArray<FASGraphicsPreset> Presets =
	{
		FASGraphicsPreset(NSLOCTEXT("ASSettings", "QualityLow", "낮음"), 0),
		FASGraphicsPreset(NSLOCTEXT("ASSettings", "QualityMedium", "중간"), 1),
		FASGraphicsPreset(NSLOCTEXT("ASSettings", "QualityHigh", "높음"), 2),
		FASGraphicsPreset(NSLOCTEXT("ASSettings", "QualityVeryHigh", "매우 높음"), MaxPlayerQualityLevel),
	};

	UPROPERTY(Config, EditAnywhere, Category="Presets")
	int32 DefaultPresetIndex = 2;

	/** Returns the first preset whose six quality levels match Current, or INDEX_NONE. */
	static int32 FindMatchingPreset(const TArray<FASGraphicsPreset>& Presets, const FASGraphicsPreset& Current);
	/** Clamps all six quality levels to the player-facing range. */
	static FASGraphicsPreset ClampPreset(FASGraphicsPreset Preset);
};
