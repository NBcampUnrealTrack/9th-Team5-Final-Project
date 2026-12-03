#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "ASOverheadHealthBarSettings.generated.h"

class UASOverheadHealthBarWidget;

USTRUCT(BlueprintType)
struct FASOverheadHealthStatusColor
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Status", meta = (ToolTip = "Gameplay tag that selects this health fill color."))
	FGameplayTag StatusTag;

	UPROPERTY(Config, EditAnywhere, Category = "Status", meta = (ToolTip = "Health bar fill color while the status tag is active."))
	FLinearColor Color = FLinearColor::White;

	UPROPERTY(Config, EditAnywhere, Category = "Status", meta = (ToolTip = "Higher values take precedence when multiple status tags are active.", ClampMin = "0"))
	int32 Priority = 0;
};

/** Project settings for player overhead health bars. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Overhead Health Bar"))
class APOCALYPSESURVIVAL_API UASOverheadHealthBarSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UASOverheadHealthBarSettings();
	virtual FName GetCategoryName() const override { return FName(TEXT("Apocalypse Survival")); }
	virtual FName GetSectionName() const override { return FName(TEXT("Overhead Health Bar")); }

	UPROPERTY(Config, EditAnywhere, Category = "Widget", meta = (ToolTip = "Widget Blueprint used to display player overhead health."))
	TSoftClassPtr<UASOverheadHealthBarWidget> WidgetClass;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Width and height of the whole health bar widget (name + bar) in screen pixels.", ClampMin = "8"))
	FVector2D BarSize = FVector2D(120.f, 24.f);

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Distance above the character mesh bounds in centimeters.", ClampMin = "0", Units = "cm"))
	float HeightAboveHead = 40.f;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Maximum distance from a local player in centimeters. Zero disables the limit.", ClampMin = "0", Units = "cm"))
	float MaxVisibleDistance = 2500.f;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Interval between distance and visibility checks in seconds.", ClampMin = "0.05", Units = "s"))
	float VisibilityCheckInterval = 0.2f;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Time in seconds for the displayed health fill to reach its target. Zero updates immediately.", ClampMin = "0", Units = "s"))
	float HealthAnimationDuration = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Appearance", meta = (ToolTip = "Default health bar fill color when no configured status tag is active."))
	FLinearColor BaseFillColor = FLinearColor::White;

	UPROPERTY(Config, EditAnywhere, Category = "Status", meta = (ToolTip = "Status tags and colors that override the base health fill color."))
	TArray<FASOverheadHealthStatusColor> StatusColors;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Show this character's health bar to its local player."))
	bool bShowForLocalPlayer = true;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Hide the health bar when the character is dead or has no health."))
	bool bHideWhenDead = true;

	UPROPERTY(Config, EditAnywhere, Category = "Visibility", meta = (ToolTip = "Hide the health bar while the character is at full health."))
	bool bHideWhenFullHealth = false;
};
