#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASModuleTooltipWidget.generated.h"

struct FASModulePresentation;
class UTexture2D;

/** Module hover details; layout and typography are authored in WBP_ModuleTooltip. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASModuleTooltipWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	static void Attach(UUserWidget* Target, const FASModulePresentation& Details, UTexture2D* Icon);
	void SetDetails(const FASModulePresentation& Details, UTexture2D* Icon);
protected:
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> ModuleNameText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> CategoryText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> DescriptionText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UTextBlock> OptionsText;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UWidget> OptionsSection;
	UPROPERTY(meta=(BindWidget)) TObjectPtr<class UImage> ModuleIcon;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<class UWidget> IconFallback;
};
