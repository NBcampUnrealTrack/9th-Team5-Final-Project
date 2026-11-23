#pragma once

#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASOffscreenIndicatorViewModel.generated.h"

class APlayerController;
class APlayerState;

USTRUCT(BlueprintType)
struct FASOffscreenIndicatorEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	TWeakObjectPtr<APlayerState> PlayerState;
	UPROPERTY(BlueprintReadOnly)
	FString Name;
	UPROPERTY(BlueprintReadOnly)
	FVector2D ScreenPosition = FVector2D::ZeroVector;
	UPROPERTY(BlueprintReadOnly)
	float AngleDegrees = 0.0f;
	UPROPERTY(BlueprintReadOnly)
	FLinearColor Color = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly)
	bool bLocal = false;
	UPROPERTY(BlueprintReadOnly)
	int32 PaletteIndex = INDEX_NONE;

	bool operator==(const FASOffscreenIndicatorEntry& Other) const
	{
		return PlayerState == Other.PlayerState && Name == Other.Name && ScreenPosition == Other.ScreenPosition
			&& FMath::IsNearlyEqual(AngleDegrees, Other.AngleDegrees) && Color == Other.Color && bLocal == Other.bLocal
			&& PaletteIndex == Other.PaletteIndex;
	}
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASOffscreenIndicatorViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** Refreshes offscreen player entries from the local player's view. */
	void Refresh(APlayerController* Owner, const FVector2D& ViewportSize);
	/** Sets the inset used for edge placement. */
	void SetMargin(float InMargin) { Margin = FMath::Max(0.0f, InMargin); }
	/** Applies presentation colors supplied by the owning widget. */
	void SetColors(const TArray<FLinearColor>& AllyColors, const FLinearColor& LocalColor);
	const TArray<FASOffscreenIndicatorEntry>& GetEntries() const { return Entries; }

private:
	float Margin = 0.0f;
	UPROPERTY(BlueprintReadOnly, FieldNotify, meta = (AllowPrivateAccess = "true"))
	TArray<FASOffscreenIndicatorEntry> Entries;
};
