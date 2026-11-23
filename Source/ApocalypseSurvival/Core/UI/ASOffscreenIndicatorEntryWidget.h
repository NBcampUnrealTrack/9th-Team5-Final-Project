#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/UI/ViewModels/ASOffscreenIndicatorViewModel.h"
#include "ASOffscreenIndicatorEntryWidget.generated.h"

class UImage;
class UTextBlock;

UCLASS(Blueprintable, meta = (DisplayName = "AS Offscreen Indicator Entry"))
class APOCALYPSESURVIVAL_API UASOffscreenIndicatorEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Updates the arrow, name, position and tint for this pooled entry. */
	UFUNCTION(BlueprintCallable, Category = "Offscreen Indicator")
	void SetEntry(const FASOffscreenIndicatorEntry& Entry);

protected:
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> ArrowImage;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> TintImage;
};
