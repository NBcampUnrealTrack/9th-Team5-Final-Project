#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASAmmoImpactVisual.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Engine/DataAsset.h"
#include "InputCoreTypes.h"
#include "ASAmmoCatalog.generated.h"

class UASAmmoWheelWidget;
class UASItemDefinition;

UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASAmmoCatalog : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** First is the shared basic ammunition, followed by the wheel and cycle order. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo")
	TArray<TObjectPtr<UASItemDefinition>> Choices;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo")
	FText StandardAmmoLabel;

	UPROPERTY(EditAnywhere, Category = "Wheel")
	TSoftClassPtr<UASAmmoWheelWidget> WheelClass;

	UPROPERTY(EditAnywhere, Category = "Wheel")
	FKey ShortcutKey;

	UPROPERTY(EditAnywhere, Category = "Wheel", meta = (ClampMin = "0.01", Units = "s"))
	float HoldSeconds = 0.32f;

	UPROPERTY(EditAnywhere, Category = "Wheel")
	int32 WheelZOrder = 20;

	UPROPERTY(EditAnywhere, Category = "Wheel", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SelectionDeadZone = 0.095f;

	UPROPERTY(EditAnywhere, Category = "Wheel", meta = (ClampMin = "0.0"))
	float InitialPointerMovement = 16.f;

	UPROPERTY(EditAnywhere, Category = "Effects")
	TMap<EASElement, FASAmmoImpactVisual> ImpactVisuals;

	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ClampMin = "0.0", Units = "s"))
	float MaxVisualLoadDelay = 0.75f;

	static UASAmmoCatalog* LoadConfigured();
	bool HasValidChoices() const;
	TArray<FSoftObjectPath> GetImpactVisualPaths(bool bIncludeVolumes) const;
	void PrefetchVolumeImpacts() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
