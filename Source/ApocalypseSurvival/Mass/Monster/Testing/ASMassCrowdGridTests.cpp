#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"
#include "Math/RandomStream.h"

#include <limits>

namespace ASMassCrowdGridTests
{
namespace
{
	constexpr auto GridTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr float Unreachable = std::numeric_limits<float>::infinity();
	constexpr int32 InnerCornerX = 15;
	constexpr int32 InnerCornerY = 35;
	constexpr int32 CorridorWidth = 20;
	constexpr int32 BarricadeFirstX = 14;
	constexpr int32 BarricadeApproachX = BarricadeFirstX - 5;
	constexpr int32 BarricadeCenterY = 16;
	constexpr int32 BarricadeWidth = 4;
	constexpr float BarricadeCrossingSeconds = 4.0f;

	FASCrowdGridBuildInput MakeGrid(int32 Size, bool bWalkable = false)
	{
		FASCrowdGridBuildInput Input;
		Input.Size = Size;
		Input.Walkable.Init(bWalkable, Size * Size);
		Input.Density.Init(0.0f, Size * Size);
		return Input;
	}

	int32 At(const FASCrowdGridBuildInput& Input, int32 X, int32 Y)
	{
		return Y * Input.Size + X;
	}

	void SetGoal(FASCrowdGridBuildInput& Input, int32 X, int32 Y)
	{
		Input.GoalCells = {At(Input, X, Y)};
		Input.GoalLocation = ASMassCrowdGrid::CellCenter(FIntPoint(X, Y), Input.CellSize) + FVector2D(1.0, 0.0);
	}

	FASCrowdGridBuildInput MakeCorner()
	{
		FASCrowdGridBuildInput Input = MakeGrid(52);
		for (int32 Y = InnerCornerY - CorridorWidth; Y < Input.Size; ++Y)
		{
			const int32 MinimumX = Y < InnerCornerY ? 0 : InnerCornerX;
			for (int32 X = MinimumX; X < InnerCornerX + CorridorWidth; ++X)
			{
				Input.Walkable[At(Input, X, Y)] = true;
			}
		}
		SetGoal(Input, 28, 48);
		return Input;
	}

	double FirstCornerTurnCells(const FASCrowdGridBuildInput& Input, const FASCrowdGridBuildOutput& Output)
	{
		for (int32 Offset = 0; Offset < CorridorWidth && InnerCornerY + Offset < Input.Size; ++Offset)
		{
			const FVector2f Direction = Output.Direction[At(Input, InnerCornerX + Offset, InnerCornerY + Offset)];
			const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Direction.Y, Direction.X));
			if (Angle >= 35.0f && Angle <= 55.0f)
			{
				return (Offset + 0.5) * UE_DOUBLE_SQRT_2;
			}
		}
		return std::numeric_limits<double>::infinity();
	}

	FASCrowdGridBuildInput MakeBarricadeCorridor()
	{
		FASCrowdGridBuildInput Input = MakeGrid(36);
		const int32 GoalX = Input.Size - 3;
		for (int32 Y = BarricadeCenterY - CorridorWidth / 2; Y < BarricadeCenterY + CorridorWidth / 2; ++Y)
		{
			for (int32 X = 0; X <= GoalX; ++X)
			{
				Input.Walkable[At(Input, X, Y)] = true;
			}
			Input.GoalCells.Add(At(Input, GoalX, Y));
		}
		Input.GoalLocation = FVector2D(GoalX + 1, BarricadeCenterY) * Input.CellSize;
		return Input;
	}

	FVector2D BarricadeCenter(const FASCrowdGridBuildInput& Input)
	{
		return FVector2D(BarricadeFirstX + 1, BarricadeCenterY) * Input.CellSize;
	}

	FVector2D BarricadeHalfExtent(const FASCrowdGridBuildInput& Input, int32 Width)
	{
		return FVector2D(1.0, Width * 0.5) * Input.CellSize;
	}

	void AddBarricadeCost(FASCrowdGridBuildInput& Input, int32 Width)
	{
		ASMassCrowdGrid::AddObstacleCrossingCost(Input, BarricadeCenter(Input), BarricadeHalfExtent(Input, Width),
			0.0, 0.0, true, BarricadeCrossingSeconds);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStraightCorridorTest, "AS.Mass.Crowd.Grid.StraightCorridor", GridTestFlags)

bool FASMassCrowdStraightCorridorTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeGrid(24);
	Input.GoalLocation = FVector2D(10000.0, 600.0);
	Input.WallCostSeconds = 0.0f;
	for (int32 Y = 7; Y < 17; ++Y)
	{
		for (int32 X = 0; X < Input.Size; ++X)
		{
			Input.Walkable[At(Input, X, Y)] = true;
		}
		Input.GoalCells.Add(At(Input, Input.Size - 1, Y));
	}

	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	float MaximumAngle = 0.0f;
	for (int32 Index = 0; Index < Input.Walkable.Num(); ++Index)
	{
		if (Input.Walkable[Index])
		{
			const FVector2f Direction = Output.Direction[Index];
			const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Direction.X, -1.0f, 1.0f)));
			MaximumAngle = FMath::Max(MaximumAngle, Angle);
		}
	}
	return TestTrue(FString::Printf(TEXT("All corridor cells stay within five degrees (maximum %.2f)"), MaximumAngle), MaximumAngle <= 5.0f);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdLCornerWallCostTest, "AS.Mass.Crowd.Grid.LCornerWallCost", GridTestFlags)

bool FASMassCrowdLCornerWallCostTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeCorner();
	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	const double CostDistance = FirstCornerTurnCells(Input, Output);
	TestTrue(TEXT("Wall cost shifts the first 45-degree heading at least two cells from the corner"),
		FMath::IsFinite(CostDistance) && CostDistance >= 2.0);

	Input.WallCostSeconds = 0.0f;
	ASMassCrowdGrid::Build(Input, Output);
	const double NoCostDistance = FirstCornerTurnCells(Input, Output);
	TestTrue(TEXT("The first 45-degree heading is within one cell without wall cost"), NoCostDistance <= 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdDensityShiftTest, "AS.Mass.Crowd.Grid.DensityShift", GridTestFlags)

bool FASMassCrowdDensityShiftTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeCorner();
	FASCrowdGridBuildOutput Empty;
	ASMassCrowdGrid::Build(Input, Empty);
	for (int32 Y = InnerCornerY - 5; Y < InnerCornerY; ++Y)
	{
		for (int32 X = InnerCornerX - 10; X < InnerCornerX; ++X)
		{
			Input.Density[At(Input, X, Y)] = 0.9f;
		}
	}
	FASCrowdGridBuildOutput Dense;
	ASMassCrowdGrid::Build(Input, Dense);
	float OutwardShift = 0.0f;
	for (int32 Y = InnerCornerY - CorridorWidth; Y < InnerCornerY; ++Y)
	{
		const int32 Index = At(Input, InnerCornerX - 12, Y);
		OutwardShift += Empty.Direction[Index].Y - Dense.Direction[Index].Y;
	}
	return TestTrue(TEXT("Dense inside edge shifts approach direction outward by at least 0.1"), OutwardShift / CorridorWidth >= 0.1f);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdUnreachableTest, "AS.Mass.Crowd.Grid.Unreachable", GridTestFlags)

bool FASMassCrowdUnreachableTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeGrid(8, true);
	for (int32 Y = 0; Y < Input.Size; ++Y)
	{
		Input.Walkable[At(Input, 4, Y)] = false;
	}
	SetGoal(Input, 1, 1);
	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	const int32 Blocked = At(Input, 6, 1);
	TestTrue(TEXT("Unreachable time is positive infinity"), Output.TimeToGoal[Blocked] == Unreachable);
	TestTrue(TEXT("Unreachable direction is zero"), Output.Direction[Blocked].IsZero());
	FVector2f Direction;
	float Time;
	TestFalse(TEXT("Sampling the disconnected component fails"), ASMassCrowdGrid::Sample(Input.OriginCell, Input.Size, Input.CellSize,
		Input.Walkable, Output.TimeToGoal, Output.Direction,
		ASMassCrowdGrid::CellCenter(FIntPoint(6, 1), Input.CellSize), Direction, Time));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdNoNaNTest, "AS.Mass.Crowd.Grid.NoNaN", GridTestFlags)

bool FASMassCrowdNoNaNTest::RunTest(const FString& Parameters)
{
	FRandomStream Random(0x123abc);
	for (int32 Scenario = 0; Scenario < 100; ++Scenario)
	{
		FASCrowdGridBuildInput Input = MakeGrid(Random.RandRange(8, 24));
		for (int32 Index = 0; Index < Input.Walkable.Num(); ++Index)
		{
			Input.Walkable[Index] = Random.FRand() >= 0.3f;
			Input.Density[Index] = Random.FRandRange(0.0f, 1.5f);
		}
		Input.Walkable[At(Input, 0, 0)] = true;
		SetGoal(Input, 0, 0);
		FASCrowdGridBuildOutput Output;
		ASMassCrowdGrid::Build(Input, Output);
		for (int32 Index = 0; Index < Output.TimeToGoal.Num(); ++Index)
		{
			if (FMath::IsNaN(Output.TimeToGoal[Index]) || Output.Direction[Index].ContainsNaN())
			{
				AddError(FString::Printf(TEXT("NaN in scenario %d at cell %d"), Scenario, Index));
				return false;
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSamplingTest, "AS.Mass.Crowd.Grid.Sampling", GridTestFlags)

bool FASMassCrowdSamplingTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeGrid(2);
	Input.Walkable[At(Input, 0, 0)] = true;
	Input.Walkable[At(Input, 1, 1)] = true;
	const TArray<float> Times = {2.0f, Unreachable, Unreachable, 100.0f};
	const TArray<FVector2f> Directions = {FVector2f(1.0f, 0.0f), FVector2f::ZeroVector, FVector2f::ZeroVector, FVector2f(0.0f, 1.0f)};
	FVector2f Direction;
	float Time;
	if (!TestTrue(TEXT("Fallback to the base cell is valid"), ASMassCrowdGrid::Sample(Input.OriginCell, Input.Size, Input.CellSize,
		Input.Walkable, Times, Directions, FVector2D(49.0, 49.0), Direction, Time)))
	{
		return false;
	}
	TestTrue(TEXT("The diagonal cell behind a blocked corner does not change direction"), Direction.Equals(FVector2f(1.0f, 0.0f)));
	TestEqual(TEXT("The diagonal cell does not change the sample time"), Time, 2.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdPlaneFilterTest, "AS.Mass.Crowd.Grid.PlaneFilter", GridTestFlags)

bool FASMassCrowdPlaneFilterTest::RunTest(const FString& Parameters)
{
	const TArray<TArray<FVector>> Polygons = {
		{FVector(-100.0, -100.0, 0.0), FVector(0.0, -100.0, 0.0), FVector(0.0, 0.0, 0.0), FVector(-100.0, 0.0, 0.0)},
		{FVector(-100.0, -100.0, 300.0), FVector(0.0, -100.0, 300.0), FVector(0.0, 0.0, 300.0), FVector(-100.0, 0.0, 300.0)}
	};
	TBitArray<> Walkable;
	TestEqual(TEXT("One above-plane polygon is skipped"),
		ASMassCrowdGrid::RasterizePolygons(Polygons, 0.0f, 60.0f, FIntPoint(-2, -2), Walkable, 50.0f, 4), 1);
	TestEqual(TEXT("The plane polygon covers four cells"), Walkable.CountSetBits(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBarricadeCostDetourTest,
	"AS.Mass.Crowd.Grid.BarricadeCostDetour", GridTestFlags)

bool FASMassCrowdBarricadeCostDetourTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeBarricadeCorridor();
	Input.MinSpeedFactor = 0.5f;
	AddBarricadeCost(Input, BarricadeWidth);
	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);

	TestEqual(TEXT("The lower edge only touches the barricade"),
		Input.ObstacleCostSeconds[At(Input, BarricadeFirstX, BarricadeCenterY - 3)], 0.0f);
	TestEqual(TEXT("The upper edge only touches the barricade"),
		Input.ObstacleCostSeconds[At(Input, BarricadeFirstX, BarricadeCenterY + 2)], 0.0f);
	float LateralSum = 0.0f;
	for (int32 Y = BarricadeCenterY - BarricadeWidth / 2; Y < BarricadeCenterY + BarricadeWidth / 2; ++Y)
	{
		const int32 ObstacleCell = At(Input, BarricadeFirstX, Y);
		TestTrue(TEXT("The obstacle cells remain walkable"), Input.Walkable[ObstacleCell]);
		TestEqual(TEXT("The two-cell thickness receives two seconds per cell"), Input.ObstacleCostSeconds[ObstacleCell], 2.0f);
		TestEqual(TEXT("The obstacle leaves monster density unchanged"), Input.Density[ObstacleCell], 0.0f);
		const float Lateral = Output.Direction[At(Input, BarricadeApproachX, Y)].Y;
		const float TowardEnd = Y < BarricadeCenterY ? -Lateral : Lateral;
		TestTrue(TEXT("Direction bends toward the nearer barricade end"), TowardEnd > 0.0f);
		LateralSum += FMath::Abs(Lateral);
	}
	return TestTrue(TEXT("Mean lateral magnitude five cells ahead is at least 0.2"),
		LateralSum / BarricadeWidth >= 0.2f);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBarricadeCostOnlyRouteTest,
	"AS.Mass.Crowd.Grid.BarricadeCostOnlyRoute", GridTestFlags)

bool FASMassCrowdBarricadeCostOnlyRouteTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeBarricadeCorridor();
	const int32 BeforeBarricade = At(Input, BarricadeApproachX, BarricadeCenterY);
	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	const float BaseTravelTime = Output.TimeToGoal[BeforeBarricade];
	AddBarricadeCost(Input, CorridorWidth);
	ASMassCrowdGrid::Build(Input, Output);

	const int32 LeftEdge = BarricadeCenterY - CorridorWidth / 2;
	const int32 RightEdge = BarricadeCenterY + CorridorWidth / 2 - 1;
	TestEqual(TEXT("The near edge of the corridor carries the crossing cost"),
		Input.ObstacleCostSeconds[At(Input, BarricadeFirstX, LeftEdge)], 2.0f);
	TestEqual(TEXT("The far edge of the corridor carries the crossing cost"),
		Input.ObstacleCostSeconds[At(Input, BarricadeFirstX, RightEdge)], 2.0f);
	TestTrue(TEXT("Travel time before the barricade is finite"), FMath::IsFinite(Output.TimeToGoal[BeforeBarricade]));
	TestTrue(TEXT("Direction points toward the barricade"), Output.Direction[BeforeBarricade].X > 0.9f);
	TestTrue(TEXT("A straight crossing adds four seconds"),
		FMath::IsNearlyEqual(Output.TimeToGoal[BeforeBarricade] - BaseTravelTime, BarricadeCrossingSeconds, 0.001f));

	// A real 40 cm barricade can cover one cell or straddle the boundary between two.
	for (const int32 CoveredColumns : {1, 2})
	{
		Input.ObstacleCostSeconds.Reset();
		const double CenterOffsetX = CoveredColumns == 1 ? -0.5 * Input.CellSize : 0.0;
		const FVector2D Center = BarricadeCenter(Input) + FVector2D(CenterOffsetX, 0.0);
		const FVector2D HalfExtent(20.0, CorridorWidth * 0.5 * Input.CellSize);
		ASMassCrowdGrid::AddObstacleCrossingCost(Input, Center, HalfExtent, 0.0, 0.0, true, BarricadeCrossingSeconds);
		ASMassCrowdGrid::Build(Input, Output);

		TestEqual(TEXT("The first column carries its share of the thin barricade cost"),
			Input.ObstacleCostSeconds[At(Input, BarricadeFirstX, BarricadeCenterY)],
			BarricadeCrossingSeconds / CoveredColumns);
		TestEqual(TEXT("The second column is charged only when the thin barricade straddles the boundary"),
			Input.ObstacleCostSeconds[At(Input, BarricadeFirstX + 1, BarricadeCenterY)],
			CoveredColumns == 2 ? BarricadeCrossingSeconds / CoveredColumns : 0.0f);
		TestTrue(TEXT("Either placement still adds four seconds to the only route"),
			FMath::IsNearlyEqual(Output.TimeToGoal[BeforeBarricade] - BaseTravelTime, BarricadeCrossingSeconds, 0.001f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBarricadeCostRemovedTest,
	"AS.Mass.Crowd.Grid.BarricadeCostRemoved", GridTestFlags)

bool FASMassCrowdBarricadeCostRemovedTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeBarricadeCorridor();
	AddBarricadeCost(Input, BarricadeWidth);
	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	const int32 AtDetour = At(Input, BarricadeApproachX, BarricadeCenterY);
	const float DetourTime = Output.TimeToGoal[AtDetour];

	Input.ObstacleCostSeconds.Reset();
	ASMassCrowdGrid::Build(Input, Output);
	TestTrue(TEXT("Removing the crossing cost reduces route time"), Output.TimeToGoal[AtDetour] < DetourTime);
	for (int32 Y = BarricadeCenterY - BarricadeWidth / 2; Y < BarricadeCenterY + BarricadeWidth / 2; ++Y)
	{
		const FVector2f Direction = Output.Direction[At(Input, BarricadeApproachX, Y)];
		TestTrue(TEXT("The straight route returns after removing the cost"),
			Direction.X > 0.99f && FMath::IsNearlyZero(Direction.Y));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBarricadeAsGoalTest, "AS.Mass.Crowd.Grid.BarricadeAsGoal", GridTestFlags)

bool FASMassCrowdBarricadeAsGoalTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeBarricadeCorridor();
	ASMassCrowdGrid::SelectObstacleGoalCells(Input, BarricadeCenter(Input), BarricadeHalfExtent(Input, CorridorWidth),
		0.0, 0.0, true, 150.0f);

	FASCrowdGridBuildOutput Output;
	ASMassCrowdGrid::Build(Input, Output);
	TestEqual(TEXT("The walkable cell at the first face is a goal"),
		Output.TimeToGoal[At(Input, BarricadeFirstX - 1, BarricadeCenterY)], 0.0f);
	TestEqual(TEXT("The walkable cell at the opposite face is a goal"),
		Output.TimeToGoal[At(Input, BarricadeFirstX + 2, BarricadeCenterY)], 0.0f);
	TestTrue(TEXT("A monster on the first side can reach the target"),
		FMath::IsFinite(Output.TimeToGoal[At(Input, 1, BarricadeCenterY)]));
	TestTrue(TEXT("A monster on the opposite side can reach the target"),
		FMath::IsFinite(Output.TimeToGoal[At(Input, 32, BarricadeCenterY)]));
	const int32 InsideCell = At(Input, BarricadeFirstX, BarricadeCenterY);
	TestTrue(TEXT("The walkable cell inside the body is not a goal"),
		Input.Walkable[InsideCell] && !Input.GoalCells.Contains(InsideCell));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdRotatedBarricadeCostTest,
	"AS.Mass.Crowd.Grid.RotatedBarricadeCost", GridTestFlags)

bool FASMassCrowdRotatedBarricadeCostTest::RunTest(const FString& Parameters)
{
	FASCrowdGridBuildInput Input = MakeGrid(9, true);
	Input.OriginCell = FIntPoint(-5, 7);
	Input.Density.Init(0.25f, Input.Density.Num());
	const int32 NonWalkableCell = At(Input, 4, 4);
	Input.Walkable[NonWalkableCell] = false;
	const FVector2D Center = ASMassCrowdGrid::CellCenter(Input.OriginCell + FIntPoint(4, 4), Input.CellSize);
	const FVector2D HalfExtent(40.0, 100.0);
	ASMassCrowdGrid::AddObstacleCrossingCost(Input, Center, HalfExtent, UE_DOUBLE_PI / 4.0, 0.0, true,
		BarricadeCrossingSeconds);

	// Actual intersection covers these five rows, including cells whose center lies outside the OBB.
	constexpr int32 FirstXByRow[] = {4, 3, 2, 2, 3};
	constexpr int32 LastXByRow[] = {5, 6, 6, 5, 4};
	constexpr int32 FootprintRows = UE_ARRAY_COUNT(FirstXByRow);
	float CenterRowCost = 0.0f;
	for (int32 Y = 0; Y < Input.Size; ++Y)
	{
		const int32 Row = Y - 2;
		for (int32 X = 0; X < Input.Size; ++X)
		{
			const bool bOverlaps = Row >= 0 && Row < FootprintRows
				&& X >= FirstXByRow[Row] && X <= LastXByRow[Row];
			const int32 Index = At(Input, X, Y);
			if ((Input.ObstacleCostSeconds[Index] > 0.0f) != bOverlaps || Input.Density[Index] != 0.25f)
			{
				AddError(FString::Printf(TEXT("Rotated obstacle cost or monster density mismatched at (%d, %d)"), X, Y));
				return false;
			}
			if (Y == 4)
			{
				CenterRowCost += Input.ObstacleCostSeconds[Index];
			}
		}
	}
	TestTrue(TEXT("The rotated obstacle center crossing has the same four-second budget"),
		FMath::IsNearlyEqual(CenterRowCost, BarricadeCrossingSeconds));
	TestFalse(TEXT("An overlap cost does not make a non-walkable cell walkable"), Input.Walkable[NonWalkableCell]);

	Input.ObstacleCostSeconds.Reset();
	const FVector2D CellBoundaryCenter = Center + FVector2D(Input.CellSize * 0.5, 0.0);
	ASMassCrowdGrid::AddObstacleCrossingCost(Input, CellBoundaryCenter, FVector2D(20.0, 100.0), 0.0, 0.0, true,
		BarricadeCrossingSeconds);
	TestEqual(TEXT("A 40cm box centered on a 50cm cell boundary charges the first cell"),
		Input.ObstacleCostSeconds[At(Input, 4, 4)], 2.0f);
	TestEqual(TEXT("A 40cm box centered on a 50cm cell boundary charges the second cell"),
		Input.ObstacleCostSeconds[At(Input, 5, 4)], 2.0f);
	TestEqual(TEXT("The separated neighboring cell has no obstacle cost"), Input.ObstacleCostSeconds[At(Input, 3, 4)], 0.0f);
	return true;
}
} // namespace ASMassCrowdGridTests

#endif
