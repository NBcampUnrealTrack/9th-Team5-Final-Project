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
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
	int32 Shadow = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
	int32 Texture = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
	int32 Effects = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
	int32 AntiAliasing = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
	int32 GlobalIllumination = 0;
	UPROPERTY(EditAnywhere, Config, Category="Preset", meta=(ClampMin="0", ClampMax="4"))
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
	UPROPERTY(Config, EditAnywhere, Category="Presets", meta=(TitleProperty="DisplayName"))
	TArray<FASGraphicsPreset> Presets = {
		FASGraphicsPreset(FText::FromString(TEXT("낮음")), 0),
		FASGraphicsPreset(FText::FromString(TEXT("중간")), 1),
		FASGraphicsPreset(FText::FromString(TEXT("높음")), 2),
		FASGraphicsPreset(FText::FromString(TEXT("매우 높음")), 3),
		FASGraphicsPreset(FText::FromString(TEXT("시네마틱")), 4)
	};

	/** Returns the first preset whose six quality levels match Current, or INDEX_NONE. */
	static int32 FindMatchingPreset(const TArray<FASGraphicsPreset>& Presets, const FASGraphicsPreset& Current);
	/** Clamps all six quality levels to the engine scalability range. */
	static FASGraphicsPreset ClampPreset(FASGraphicsPreset Preset);
};
