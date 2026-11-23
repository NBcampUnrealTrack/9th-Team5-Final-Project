#include "Core/UI/ASOffscreenIndicatorMath.h"

FASOffscreenIndicatorMathResult ASOffscreenIndicatorMath::Calculate(const FVector2D& ProjectedPosition,
	bool bBehindCamera, const FVector2D& ViewportSize, float Margin)
{
	FASOffscreenIndicatorMathResult Result;
	if (ViewportSize.X <= 0.0f || ViewportSize.Y <= 0.0f)
	{
		return Result;
	}

	const float SafeMargin = FMath::Clamp(Margin, 0.0f,
		FMath::Max(0.0f, FMath::Min(ViewportSize.X, ViewportSize.Y) * 0.5f - KINDA_SMALL_NUMBER));
	const FVector2D Center = ViewportSize * 0.5f;
	const FVector2D HalfExtent = ViewportSize * 0.5f - FVector2D(SafeMargin, SafeMargin);
	const FVector2D MinPosition = Center - HalfExtent;
	const FVector2D MaxPosition = Center + HalfExtent;
	Result.bIsOnScreen = !bBehindCamera && ProjectedPosition.X >= MinPosition.X && ProjectedPosition.X <= MaxPosition.X
		&& ProjectedPosition.Y >= MinPosition.Y && ProjectedPosition.Y <= MaxPosition.Y;
	if (Result.bIsOnScreen)
	{
		Result.ScreenPosition = ProjectedPosition;
		return Result;
	}

	FVector2D Direction = ProjectedPosition - Center;
	if (bBehindCamera)
	{
		Direction *= -1.0f;
	}
	if (Direction.IsNearlyZero())
	{
		Direction = FVector2D(0.0f, -1.0f);
	}

	const float XScale = FMath::IsNearlyZero(Direction.X) ? BIG_NUMBER : HalfExtent.X / FMath::Abs(Direction.X);
	const float YScale = FMath::IsNearlyZero(Direction.Y) ? BIG_NUMBER : HalfExtent.Y / FMath::Abs(Direction.Y);
	const FVector2D EdgePosition = Center + Direction * FMath::Min(XScale, YScale);
	Result.ScreenPosition = FVector2D(FMath::Clamp(EdgePosition.X, MinPosition.X, MaxPosition.X),
		FMath::Clamp(EdgePosition.Y, MinPosition.Y, MaxPosition.Y));
	Result.AngleDegrees = FMath::RadiansToDegrees(FMath::Atan2(Direction.X, -Direction.Y));
	return Result;
}
