#include "Core/Framework/ASMoveCursorSettings.h"

float UASMoveCursorSettings::ComputeFadeOpacity(float Age, float FadeDelay, float FadeDuration, float MinOpacity, bool bSmooth)
{
	const float Duration = FMath::Max(FadeDuration, UE_KINDA_SMALL_NUMBER);
	const float Alpha = FMath::Clamp((Age - FadeDelay) / Duration, 0.0f, 1.0f);
	const float Eased = bSmooth ? FMath::SmoothStep(0.0f, 1.0f, Alpha) : Alpha;
	return FMath::Lerp(1.0f, FMath::Clamp(MinOpacity, 0.0f, 1.0f), Eased);
}
