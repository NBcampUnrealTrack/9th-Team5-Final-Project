#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "ASMoveCursorSettings.generated.h"

/** Project settings for the right-click move indicator fade-out. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Move Cursor"))
class APOCALYPSESURVIVAL_API UASMoveCursorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return FName(TEXT("Apocalypse Survival")); }
	virtual FName GetSectionName() const override { return FName(TEXT("Move Cursor")); }

	/** Opacity of the ground ring at Age seconds: 1 before the delay, MinOpacity once the fade is done. */
	static float ComputeFadeOpacity(float Age, float FadeDelay, float FadeDuration, float MinOpacity, bool bSmooth);

	/** Seconds the ring stays fully opaque after the click before it starts fading. */
	UPROPERTY(Config, EditAnywhere, Category = "Fade", meta = (ToolTip = "Seconds the ring stays fully opaque after the click before it starts fading.", ClampMin = "0", Units = "Seconds"))
	float FadeDelay = 0.35f;

	/** Seconds the ring takes to go from opaque to MinOpacity. The indicator is removed when this ends. */
	UPROPERTY(Config, EditAnywhere, Category = "Fade", meta = (ToolTip = "Seconds the ring takes to go from opaque to the minimum opacity. The indicator is removed when the fade ends.", ClampMin = "0.05", Units = "Seconds"))
	float FadeDuration = 0.9f;

	/** Opacity reached at the end of the fade. 0 fades out completely. */
	UPROPERTY(Config, EditAnywhere, Category = "Fade", meta = (ToolTip = "Opacity reached at the end of the fade, right before the indicator is removed. 0 fades out completely.", ClampMin = "0", ClampMax = "1"))
	float MinOpacity = 0.0f;

	/** Ease the fade with SmoothStep instead of a straight line. */
	UPROPERTY(Config, EditAnywhere, Category = "Fade", meta = (ToolTip = "Ease the fade in and out (SmoothStep) instead of fading linearly."))
	bool bSmoothFade = true;
};
