#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Styling/SlateColor.h"
#include "ASMapZoneEventRowWidget.generated.h"

class UTextBlock;
struct FASZoneEventPanelEntry;

UCLASS()
class APOCALYPSESURVIVAL_API UASMapZoneEventRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetEntry(const FASZoneEventPanelEntry& Entry);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DescText;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Zone Event")
	FLinearColor IdleColor = FLinearColor(0.88f, 0.88f, 0.88f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Zone Event")
	FLinearColor WarningColor = FLinearColor(1.0f, 0.78f, 0.35f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Zone Event")
	FLinearColor ActiveColor = FLinearColor(1.0f, 0.45f, 0.3f);

private:
	FSlateColor DefaultNameColor;
};
