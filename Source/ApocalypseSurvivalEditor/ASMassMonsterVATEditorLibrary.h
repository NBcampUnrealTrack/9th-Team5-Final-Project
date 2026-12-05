#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ASMassMonsterVATEditorLibrary.generated.h"

class UAnimToTextureDataAsset;

UCLASS()
class UASMassMonsterVATEditorLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Measure deformed positions in VAT mesh instance space, before the instance transform. */
	UFUNCTION(BlueprintCallable, Category = "Mass Monster|VAT")
	static bool MeasureProneBounds(UAnimToTextureDataAsset* VAT, int32 DeathClipIndex,
		int32 DownedLoopClipIndex, int32 GetUpClipIndex, FBox& ProneBounds, FBox& GetUpBounds);
};
