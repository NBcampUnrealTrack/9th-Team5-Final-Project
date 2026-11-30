#include "Core/Settings/ASDisplayDefaultsSettings.h"

FIntPoint UASDisplayDefaultsSettings::PickSupportedResolution(const FIntPoint Desired, const TArray<FIntPoint>& Supported)
{
	if (Supported.IsEmpty()) return Desired;
	if (Supported.Contains(Desired)) return Desired;

	const FIntPoint* BestBelow = nullptr;
	const FIntPoint* Smallest = nullptr;
	for (const FIntPoint& Resolution : Supported)
	{
		if (!Smallest || static_cast<int64>(Resolution.X) * Resolution.Y < static_cast<int64>(Smallest->X) * Smallest->Y)
			Smallest = &Resolution;
		if (Resolution.X <= Desired.X && Resolution.Y <= Desired.Y
			&& (!BestBelow || static_cast<int64>(Resolution.X) * Resolution.Y > static_cast<int64>(BestBelow->X) * BestBelow->Y))
			BestBelow = &Resolution;
	}
	return BestBelow ? *BestBelow : *Smallest;
}

TArray<FIntPoint> UASDisplayDefaultsSettings::BuildResolutionList(const TArray<FIntPoint>& Options, const FIntPoint Current)
{
	TArray<FIntPoint> Result;
	for (const FIntPoint& Resolution : Options)
	{
		if (Resolution.X > 0 && Resolution.Y > 0) Result.AddUnique(Resolution);
	}
	if (Current.X > 0 && Current.Y > 0) Result.AddUnique(Current);
	Result.Sort([](const FIntPoint& A, const FIntPoint& B)
	{
		const int64 AreaA = static_cast<int64>(A.X) * A.Y;
		const int64 AreaB = static_cast<int64>(B.X) * B.Y;
		return AreaA == AreaB ? A.X < B.X : AreaA < AreaB;
	});
	return Result;
}
