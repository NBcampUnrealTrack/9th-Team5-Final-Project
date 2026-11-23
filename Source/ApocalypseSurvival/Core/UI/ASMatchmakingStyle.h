#pragma once

#include "CoreMinimal.h"
#include "Layout/Margin.h"

class UButton;

namespace ASMatchmakingStyle
{
	inline const FLinearColor BodyText(.94f, .95f, .97f);
	inline const FLinearColor SecondaryText(.76f, .80f, .84f);
	inline const FLinearColor AccentText(.026f, .020f, .014f);
	inline const FLinearColor WindowBackground(.016f, .021f, .027f);
	inline const FLinearColor PanelBackground(.033f, .044f, .052f);
	inline const FLinearColor ControlBorder(.19f, .22f, .25f);
	inline const FLinearColor Accent(.95f, .65f, .29f);

	void StyleButton(UButton* Button, bool bPrimary, bool bSelected = false, const FMargin& Padding = FMargin(18.f, 12.f));
}
