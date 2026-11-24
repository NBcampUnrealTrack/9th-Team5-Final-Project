#pragma once

#include "CoreMinimal.h"

/** Result of placing an offscreen indicator on the viewport edge. */
struct FASOffscreenIndicatorMathResult
{
	bool bIsOnScreen = false;
	FVector2D ScreenPosition = FVector2D::ZeroVector;
	float AngleDegrees = 0.0f;
};

/** Stateless screen-space calculations shared by the indicator and its tests. */
namespace ASOffscreenIndicatorMath
{
	/** Projects a target direction onto the viewport edge inset by Margin. */
	FASOffscreenIndicatorMathResult Calculate(const FVector2D& ProjectedPosition, bool bBehindCamera,
		const FVector2D& ViewportSize, float Margin);
}
