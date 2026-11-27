#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"

#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Misc/DefaultValueHelper.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassCrowdSettings)

namespace
{
	constexpr float DefaultCrowdDebugRadiusCm = 2500.0f;

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarCrowdDebug(
		TEXT("as.MassMonster.Crowd.Debug"), 0,
		TEXT("Crowd debug view: 0 = Off, 1 = Directions, 2 = Density, 3 = TimeToGoal, 4 = Cells and tiles."));
	TAutoConsoleVariable<FString> CVarCrowdDebugCenter(
		TEXT("as.MassMonster.Crowd.DebugCenter"), TEXT("Player"),
		TEXT("Crowd debug center: Player or two space-separated world XY coordinates in centimeters."));
	TAutoConsoleVariable<float> CVarCrowdDebugRadius(
		TEXT("as.MassMonster.Crowd.DebugRadius"), DefaultCrowdDebugRadiusCm,
		TEXT("Crowd debug draw radius in centimeters."));
#endif

	TAutoConsoleVariable<int32> CVarCrowdSolverParallel(
		TEXT("as.MassMonster.Crowd.SolverParallel"), 0,
		TEXT("Execute the independent crowd solver calculations in parallel."));
}

int32 ASMassCrowd::GetDebugMode()
{
#if !UE_BUILD_SHIPPING
	return FMath::Clamp(CVarCrowdDebug.GetValueOnGameThread(), 0, 4);
#else
	return 0;
#endif
}

TOptional<FVector2D> ASMassCrowd::GetDebugCenter()
{
#if !UE_BUILD_SHIPPING
	const FString Center = CVarCrowdDebugCenter.GetValueOnGameThread().TrimStartAndEnd();
	if (!Center.Equals(TEXT("Player"), ESearchCase::IgnoreCase))
	{
		TArray<FString> Coordinates;
		Center.ParseIntoArrayWS(Coordinates);
		FVector2D Position;
		if (Coordinates.Num() == 2 && FDefaultValueHelper::ParseDouble(Coordinates[0], Position.X)
			&& FDefaultValueHelper::ParseDouble(Coordinates[1], Position.Y)
			&& FMath::IsFinite(Position.X) && FMath::IsFinite(Position.Y))
		{
			return Position;
		}
	}
#endif
	return {};
}

float ASMassCrowd::GetDebugRadius()
{
#if !UE_BUILD_SHIPPING
	const float Radius = CVarCrowdDebugRadius.GetValueOnGameThread();
	return FMath::IsFinite(Radius) ? FMath::Max(0.0f, Radius) : DefaultCrowdDebugRadiusCm;
#else
	return DefaultCrowdDebugRadiusCm;
#endif
}

bool ASMassCrowd::IsSolverParallel()
{
	return CVarCrowdSolverParallel.GetValueOnGameThread() != 0;
}
