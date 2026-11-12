#include "Characters/Enemy/Data/ASMonsterDefinition.h"

#if WITH_EDITOR

#include "Misc/DataValidation.h"

EDataValidationResult UASMonsterDefinition::IsDataValid(FDataValidationContext& Context) const
{
    EDataValidationResult Result = Super::IsDataValid(Context);
    if (!HitPresentation.bEnabled)
    {
        return Result;
    }

    auto AddError = [&Context, &Result](const TCHAR* Message)
    {
        Context.AddError(FText::FromString(Message));
        Result = EDataValidationResult::Invalid;
    };

    if (!IsValid(HitPresentation.HitFlashOverlayMaterial))
    {
        AddError(TEXT("Enabled HitPresentation requires HitFlashOverlayMaterial."));
    }
    if (!IsValid(HitPresentation.OutlineMaterial))
    {
        AddError(TEXT("Enabled HitPresentation requires OutlineMaterial."));
    }
    if (!FMath::IsFinite(HitPresentation.FlashDuration) || HitPresentation.FlashDuration < 0.01f)
    {
        AddError(TEXT("HitPresentation FlashDuration must be finite and at least 0.01 seconds."));
    }
    if (!FMath::IsFinite(HitPresentation.OutlineWidth) || HitPresentation.OutlineWidth < 0.0f)
    {
        AddError(TEXT("HitPresentation OutlineWidth must be finite and nonnegative."));
    }
    if (!FMath::IsFinite(HitPresentation.NormalOutlineEmissiveStrength)
        || HitPresentation.NormalOutlineEmissiveStrength < 0.0f
        || !FMath::IsFinite(HitPresentation.HitOutlineEmissiveStrength)
        || HitPresentation.HitOutlineEmissiveStrength < 0.0f)
    {
        AddError(TEXT("HitPresentation emissive strengths must be finite and nonnegative."));
    }

    return Result;
}

#endif
