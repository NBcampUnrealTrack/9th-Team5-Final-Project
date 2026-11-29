#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASOverheadActivitySettings.generated.h"

class UASOverheadActivityWidget;
class UTexture2D;

/** Project Settings for player overhead activity indicators. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Overhead Activity"))
class APOCALYPSESURVIVAL_API UASOverheadActivitySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASOverheadActivitySettings();
	virtual FName GetCategoryName() const override { return FName(TEXT("Apocalypse Survival")); }
	virtual FName GetSectionName() const override { return FName(TEXT("Overhead Activity")); }

	UPROPERTY(Config, EditAnywhere, Category = "Icons", meta = (ToolTip = "Texture shown while the player inventory is open."))
	TSoftObjectPtr<UTexture2D> InventoryIcon;

	UPROPERTY(Config, EditAnywhere, Category = "Icons", meta = (ToolTip = "Texture shown while the player crafting window is open."))
	TSoftObjectPtr<UTexture2D> CraftingIcon;

	UPROPERTY(Config, EditAnywhere, Category = "Widget", meta = (ToolTip = "Widget Blueprint used to display the activity icon."))
	TSoftClassPtr<UASOverheadActivityWidget> WidgetClass;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Width and height of the icon in screen pixels.", ClampMin = "8"))
	float IconSize = 40.f;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Distance above the character mesh bounds in centimeters.", ClampMin = "0", Units = "cm"))
	float HeightAboveHead = 30.f;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Maximum distance from a local player in centimeters. Zero disables the limit.", ClampMin = "0", Units = "cm"))
	float MaxVisibleDistance = 2500.f;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Time in seconds to fade the icon in or out.", ClampMin = "0", Units = "s"))
	float FadeTime = 0.15f;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Show the local player's own activity icon."))
	bool bShowForLocalPlayer = true;
};
