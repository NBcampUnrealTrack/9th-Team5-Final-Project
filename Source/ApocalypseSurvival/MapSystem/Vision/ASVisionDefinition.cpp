#include "MapSystem/Vision/ASVisionDefinition.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterTags.h"
#include "Characters/Player/ASPlayerCharacter.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UASVisionDefinition::UASVisionDefinition()
{
	AutoVisionSourceClasses = { AASPlayerCharacter::StaticClass() };
	AutoVisibilityTargetClasses = { AASMonsterCharacter::StaticClass() };
	AttackRevealAbilityTags.AddTag(ASGameplayTags::Ability_Monster_Attack);
}

bool UASVisionDefinition::ValidateDefinition(TArray<FString>& OutErrors, TArray<FString>* OutWarnings) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();

	if (!FMath::IsFinite(Settings.DayVisionRadius) || Settings.DayVisionRadius <= 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: DayVisionRadius must be positive."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.NightVisionRadius) || Settings.NightVisionRadius <= 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: NightVisionRadius must be positive."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.DayNightBlendSeconds) || Settings.DayNightBlendSeconds < 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: DayNightBlendSeconds must be non-negative."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.DayNightBlendLeadRatio) || Settings.DayNightBlendLeadRatio < 0.0f
		|| Settings.DayNightBlendLeadRatio > 1.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: DayNightBlendLeadRatio must be finite and in 0..1."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.DayNightUnplannedBlendRatio) || Settings.DayNightUnplannedBlendRatio < 0.0f
		|| Settings.DayNightUnplannedBlendRatio > 1.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: DayNightUnplannedBlendRatio must be finite and in 0..1."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.VisionMultiplierBlendSeconds) || Settings.VisionMultiplierBlendSeconds < 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: VisionMultiplierBlendSeconds must be non-negative."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.UpdateHz) || Settings.UpdateHz <= 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: UpdateHz must be positive."), *AssetName));
	}
	// 에디터 범위 밖 값은 실행 중 잘라 쓰므로 시야를 끄지 않고 경고만 한다.
	else if (OutWarnings && (Settings.UpdateHz < 1.0f || Settings.UpdateHz > 60.0f))
	{
		OutWarnings->Add(FString::Printf(TEXT("%s: UpdateHz (%g) is outside 1..60; it is clamped to %g at runtime."),
			*AssetName, Settings.UpdateHz, FMath::Clamp(Settings.UpdateHz, 1.0f, 60.0f)));
	}

	if (!FMath::IsFinite(Settings.AttackRevealSeconds) || Settings.AttackRevealSeconds < 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: AttackRevealSeconds must be non-negative."), *AssetName));
	}

	if (ExploredAlpha == 0)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: ExploredAlpha must be greater than 0; at 0 explored areas look the same as visible areas on the fog display."), *AssetName));
	}

	if (UnexploredAlpha == 0)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: UnexploredAlpha must be greater than 0; at 0 unexplored areas look the same as visible areas on the fog display."), *AssetName));
	}

	// 0인 값은 위에서 따로 보고한다.
	if (UnexploredAlpha > 0 && ExploredAlpha >= UnexploredAlpha)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: ExploredAlpha (%d) must be less than UnexploredAlpha (%d)."),
			*AssetName, ExploredAlpha, UnexploredAlpha));
	}

	if (Settings.FogEdgeBlurTexels < 0 || Settings.FogEdgeBlurTexels > 8)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: FogEdgeBlurTexels must be in 0..8."), *AssetName));
	}

	if (OutWarnings && (Settings.OcclusionRayCount < 16 || Settings.OcclusionRayCount > 512))
	{
		OutWarnings->Add(FString::Printf(TEXT("%s: OcclusionRayCount (%d) is outside 16..512; it is clamped to %d at runtime."),
			*AssetName, Settings.OcclusionRayCount, FMath::Clamp(Settings.OcclusionRayCount, 16, 512)));
	}

	if (OutWarnings && (Settings.MaskResolution < 64 || Settings.MaskResolution > 2048))
	{
		OutWarnings->Add(FString::Printf(TEXT("%s: MaskResolution (%d) is outside the editor range 64..2048."),
			*AssetName, Settings.MaskResolution));
	}

	if (!FMath::IsFinite(Settings.LocalVisionSoftness) || Settings.LocalVisionSoftness < 1.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: LocalVisionSoftness must be finite and at least 1 cm."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.FogFadeSeconds) || Settings.FogFadeSeconds < 0.0f || Settings.FogFadeSeconds > 2.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: FogFadeSeconds must be finite and in 0..2."), *AssetName));
	}
	else if (OutWarnings && FMath::IsFinite(Settings.UpdateHz) && Settings.UpdateHz > 0.0f
		&& Settings.FogFadeSeconds > 1.0f / Settings.UpdateHz)
	{
		OutWarnings->Add(FString::Printf(TEXT("%s: FogFadeSeconds (%g) exceeds 1/UpdateHz (%g s); the fog fade can restart before it finishes."),
			*AssetName, Settings.FogFadeSeconds, 1.0f / Settings.UpdateHz));
	}

	if (!FMath::IsFinite(Settings.MassVisibilityBufferDistance) || Settings.MassVisibilityBufferDistance < 0.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: MassVisibilityBufferDistance must be finite and non-negative."), *AssetName));
	}

	if (!FMath::IsFinite(Settings.MassVisibilityCullDelaySeconds) || Settings.MassVisibilityCullDelaySeconds < 0.0f
		|| Settings.MassVisibilityCullDelaySeconds > 2.0f)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: MassVisibilityCullDelaySeconds must be finite and in 0..2."), *AssetName));
	}

	return OutErrors.Num() == InitialErrorCount;
}

#if WITH_EDITOR
EDataValidationResult UASVisionDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	TArray<FString> Errors;
	TArray<FString> Warnings;
	if (!ValidateDefinition(Errors, &Warnings))
	{
		for (const FString& Error : Errors)
		{
			Context.AddError(FText::FromString(Error));
		}
		Result = EDataValidationResult::Invalid;
	}
	for (const FString& Warning : Warnings)
	{
		Context.AddWarning(FText::FromString(Warning));
	}

	return Result;
}
#endif
