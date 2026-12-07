#include "Core/Settings/ASGraphicsPresetSettings.h"

FASGraphicsPreset UASGraphicsPresetSettings::ClampPreset(FASGraphicsPreset Preset)
{
	Preset.Shadow = FMath::Clamp(Preset.Shadow, 0, 4);
	Preset.Texture = FMath::Clamp(Preset.Texture, 0, 4);
	Preset.Effects = FMath::Clamp(Preset.Effects, 0, 4);
	Preset.AntiAliasing = FMath::Clamp(Preset.AntiAliasing, 0, 4);
	Preset.GlobalIllumination = FMath::Clamp(Preset.GlobalIllumination, 0, 4);
	Preset.Reflection = FMath::Clamp(Preset.Reflection, 0, 4);
	return Preset;
}

int32 UASGraphicsPresetSettings::FindMatchingPreset(const TArray<FASGraphicsPreset>& Presets, const FASGraphicsPreset& Current)
{
	for (int32 Index = 0; Index < Presets.Num(); ++Index)
	{
		const FASGraphicsPreset Preset = ClampPreset(Presets[Index]);
		if (Preset.Shadow == Current.Shadow
			&& Preset.Texture == Current.Texture
			&& Preset.Effects == Current.Effects
			&& Preset.AntiAliasing == Current.AntiAliasing
			&& Preset.GlobalIllumination == Current.GlobalIllumination
			&& Preset.Reflection == Current.Reflection)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}
