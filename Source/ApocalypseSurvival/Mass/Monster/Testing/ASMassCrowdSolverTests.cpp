#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Items/Use/ASBarricadeActor.h"
#include "MassNavigationFragments.h"
#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdFragments.h"
#include "Mass/Monster/Crowd/ASMassCrowdMove.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Crowd/ASMassCrowdSolver.h"
#include "Mass/Monster/Crowd/ASMassCrowdTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Mass/Monster/Targeting/ASMonsterTargetableComponent.h"
#include "Mass/Monster/Testing/ASMonsterDamageableTargetProbe.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UObjectGlobals.h"

struct FASMassCrowdFlowArrivalTestProbe
{
	static void SetState(UASMassCrowdFieldSubsystem& Fields, TSharedPtr<const FASCrowdField> Field,
		FASTargetHandle Blocking, const FASCrowdObstacle* Obstacle)
	{
		Fields.SetFlowArrivalTestState(MoveTemp(Field), Blocking, Obstacle);
	}
};

namespace ASMassCrowdSolverTests
{
namespace
{
	constexpr EAutomationTestFlags SolverTestFlags =
		EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter;
	constexpr float CellSize = 50.0f;
	constexpr float Padding = 5.0f;
	constexpr float DeltaTime = 0.1f;
	constexpr float DefaultRadius = 40.0f;
	constexpr double PositionTolerance = 1.e-3;

	UASMassCrowdSettings& MakeSolverSettings()
	{
		UASMassCrowdSettings& Settings = *NewObject<UASMassCrowdSettings>();
		Settings.CellSize = CellSize;
		Settings.SolverIterations = 3;
		Settings.Softness = 0.10f;
		Settings.FrontWeight = 0.25f;
		Settings.Relaxation = 0.8f;
		Settings.PriorityTieCm = 5.0f;
		return Settings;
	}

	FASCrowdSolverBody MakeBody(uint64 StableId, FVector2D Start, FVector2D Proposed, float Radius = DefaultRadius)
	{
		FASCrowdSolverBody Body;
		Body.StableId = StableId;
		Body.Start = Start;
		Body.Proposed = Proposed;
		Body.Position = Proposed;
		Body.Radius = Radius;
		Body.PairRadius = Radius;
		Body.ChaseSpeed = 200.0f;
		return Body;
	}

	FASCrowdSolverBody MakeStandingBody(uint64 StableId, FVector2D Start, FVector2D Proposed)
	{
		FASCrowdSolverBody Body = MakeBody(StableId, Start, Proposed);
		Body.Height = 2.0f * Body.Radius;
		return Body;
	}

	FASCrowdObstacle MakeBarricade(FQuat Rotation = FQuat::Identity)
	{
		FASCrowdObstacle Barricade;
		Barricade.BoxHalfExtent = FVector2D(20.0, 100.0);
		Barricade.Rotation = Rotation;
		Barricade.YawRadians = Rotation.Rotator().Yaw * UE_DOUBLE_PI / 180.0;
		Barricade.StableHash = 1;
		Barricade.bIsBox = true;
		return Barricade;
	}

	FASCrowdFrameStats Solve(TArrayView<FASCrowdSolverBody> Bodies, const UASMassCrowdSettings& Settings,
		TConstArrayView<FASCrowdObstacle> Obstacles = {}, const FASCrowdSolverQueries& Queries = {},
		bool bLimitPairCorrection = true, TConstArrayView<FVector2D> PlayerLocations = {},
		TConstArrayView<ASMassMonsterBodyCollision::FBody> StandingReservations = {})
	{
		FASCrowdFrameStats Stats;
		ASMassCrowd::SolveBodies(Bodies, Obstacles, Queries, Settings, DeltaTime, Padding, Stats,
			bLimitPairCorrection, PlayerLocations, StandingReservations);
		return Stats;
	}

	double SoftOverlap(TConstArrayView<FASCrowdSolverBody> Pair, const UASMassCrowdSettings& Settings)
	{
		const double MinimumSeparation = (Pair[0].PairRadius + Pair[1].PairRadius) * (1.0 - Settings.Softness);
		return FMath::Max(0.0, MinimumSeparation - FVector2D::Distance(Pair[0].Position, Pair[1].Position));
	}

	bool IsInsideBarricade(const FASCrowdObstacle& Barricade, const FASCrowdSolverBody& Body)
	{
		const FVector Local = Barricade.Rotation.UnrotateVector(FVector(Body.Position - Barricade.Center, 0.0));
		const double Expansion = Body.Radius + Padding - 1.0;
		return FMath::Abs(Local.X) <= Barricade.BoxHalfExtent.X + Expansion
			&& FMath::Abs(Local.Y) <= Barricade.BoxHalfExtent.Y + Expansion;
	}

	bool IsWalkableAroundWall(const FVector2D& Position)
	{
		// A single blocked column separates two walkable regions.
		return Position.X < 0.0 || Position.X >= CellSize;
	}

	TArray<FASCrowdSolverBody> MakeWallCrossingBodies(bool bWithPair)
	{
		TArray<FASCrowdSolverBody> Bodies = {
			MakeBody(1, FVector2D(-40.0, 0.0), FVector2D(80.0, 0.0))
		};
		if (bWithPair)
		{
			const FVector2D BlockerPosition(65.0, 0.0);
			Bodies.Add(MakeBody(2, BlockerPosition, BlockerPosition));
			Bodies.Last().bPairFixed = true;
		}
		return Bodies;
	}

	FASCrowdSolverQueries MakeStaticQueries(bool (*IsWalkable)(const FVector2D&))
	{
		FASCrowdSolverQueries Queries;
		Queries.IsStaticWalkable = [IsWalkable](const FASCrowdSolverBody&, const FVector2D& Position)
		{
			return IsWalkable(Position);
		};
		Queries.ClampStatic = [IsWalkable](const FASCrowdSolverBody& Body, const FVector2D& End)
		{
			return ASMassCrowd::ClampWalkableSegment(Body.Start, End, CellSize, IsWalkable);
		};
		return Queries;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdPairSeparationTest,
	"AS.Mass.Crowd.Solver.PairSeparation", SolverTestFlags)

bool FASMassCrowdPairSeparationTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FVector2D Left(-26.0, 0.0);
	const FVector2D Right(26.0, 0.0);
	const TArray<FASCrowdSolverBody> Original = {MakeBody(1, Left, Left), MakeBody(2, Right, Right)};
	const double InitialOverlap = SoftOverlap(Original, Settings);
	TArray<FASCrowdSolverBody> Bodies = Original;
	Solve(Bodies, Settings);
	const double OverlapAfterThree = SoftOverlap(Bodies, Settings);
	TestTrue(FString::Printf(TEXT("Overlap after three iterations %.6f cm is at most 1%% of %.6f cm"),
		OverlapAfterThree, InitialOverlap), OverlapAfterThree <= 0.01 * InitialOverlap);

	Settings.SolverIterations = 1;
	Bodies = Original;
	Solve(Bodies, Settings);
	const double OverlapAfterOne = SoftOverlap(Bodies, Settings);
	TestTrue(FString::Printf(TEXT("Overlap after one iteration %.6f cm is at most 21%% of %.6f cm"),
		OverlapAfterOne, InitialOverlap), OverlapAfterOne <= 0.21 * InitialOverlap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingPairStopsAtContactTest,
	"AS.Mass.Crowd.Solver.StandingPairStopsAtContact", SolverTestFlags)

bool FASMassCrowdStandingPairStopsAtContactTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.Softness = 0.0f;
	const FVector2D Contact(DefaultRadius, 0.0);
	const FVector2D OverlappingProposal = Contact * 0.5;
	TArray<FASCrowdSolverBody> Touching = {
		MakeStandingBody(1, -Contact, -OverlappingProposal),
		MakeStandingBody(2, Contact, OverlappingProposal)
	};
	Solve(Touching, Settings);
	TestTrue(TEXT("The left monster keeps its start when moving inward from contact"),
		Touching[0].Position.Equals(-Contact, PositionTolerance));
	TestTrue(TEXT("The right monster keeps its start when moving inward from contact"),
		Touching[1].Position.Equals(Contact, PositionTolerance));

	const FVector2D SeparatedStart = Contact * 2.0;
	TArray<FASCrowdSolverBody> Approaching = {
		MakeStandingBody(1, -SeparatedStart, -OverlappingProposal),
		MakeStandingBody(2, SeparatedStart, OverlappingProposal)
	};
	Solve(Approaching, Settings);
	TestTrue(TEXT("The left monster advances to contact through the open gap"),
		Approaching[0].Position.Equals(-Contact, PositionTolerance));
	TestTrue(TEXT("The right monster advances to contact through the open gap"),
		Approaching[1].Position.Equals(Contact, PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingPairPreservesTangentTest,
	"AS.Mass.Crowd.Solver.StandingPairPreservesTangent", SolverTestFlags)

bool FASMassCrowdStandingPairPreservesTangentTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.Softness = 0.0f;
	const FVector2D Contact(DefaultRadius, 0.0);
	const FVector2D Tangent(0.0, DefaultRadius);
	const FVector2D Inward = Contact * 0.5;
	TArray<FASCrowdSolverBody> Bodies = {
		MakeStandingBody(1, -Contact, -Contact + Inward + Tangent),
		MakeStandingBody(2, Contact, Contact - Inward - Tangent)
	};
	Solve(Bodies, Settings);
	TestTrue(TEXT("The first monster keeps its full tangential travel without moving inward"),
		Bodies[0].Position.Equals(-Contact + Tangent, PositionTolerance));
	TestTrue(TEXT("The second monster keeps its full tangential travel without moving inward"),
		Bodies[1].Position.Equals(Contact - Tangent, PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingPairNoTunnelTest,
	"AS.Mass.Crowd.Solver.StandingPairNoTunnel", SolverTestFlags)

bool FASMassCrowdStandingPairNoTunnelTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.Softness = 0.0f;
	const FVector2D Contact(DefaultRadius, 0.0);
	const FVector2D Start = Contact * 3.0;
	TArray<FASCrowdSolverBody> Bodies = {MakeStandingBody(1, -Start, Start), MakeStandingBody(2, Start, -Start)};
	Solve(Bodies, Settings);
	TestTrue(TEXT("The left monster stops on its own side of the contact"),
		Bodies[0].Position.Equals(-Contact, PositionTolerance));
	TestTrue(TEXT("The right monster stops on its own side of the contact"),
		Bodies[1].Position.Equals(Contact, PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingQueueStopsAtWallTest,
	"AS.Mass.Crowd.Solver.StandingQueueStopsAtWall", SolverTestFlags)

bool FASMassCrowdStandingQueueStopsAtWallTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.Softness = 0.0f;
	const int32 BodyCount = Settings.SolverIterations + 3;
	const FVector2D Spacing(2.0 * DefaultRadius, 0.0);
	const FVector2D Step(DefaultRadius * 0.5, 0.0);
	TArray<FASCrowdSolverBody> Bodies;
	Bodies.Reserve(BodyCount);
	for (int32 Index = 0; Index < BodyCount; ++Index)
	{
		const FVector2D Start = Spacing * (Index - BodyCount + 1);
		Bodies.Add(MakeStandingBody(Index + 1, Start, Start + Step));
	}
	const FASCrowdSolverQueries Queries = MakeStaticQueries([](const FVector2D& Position) { return Position.X <= 0.0; });
	Solve(Bodies, Settings, {}, Queries);
	for (const FASCrowdSolverBody& Body : Bodies)
	{
		TestTrue(FString::Printf(TEXT("Standing body %llu stops in the queue without entering its neighbor"), Body.StableId),
			Body.Position.Equals(Body.Start, PositionTolerance));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingPairPreservesStartRecoveryTest,
	"AS.Mass.Crowd.Solver.StandingPairPreservesStartRecovery", SolverTestFlags)

bool FASMassCrowdStandingPairPreservesStartRecoveryTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.Softness = 0.0f;
	const FVector2D InvalidStart(DefaultRadius * 0.5, CellSize * 0.5);
	const FVector2D NeighborStart = InvalidStart - FVector2D(DefaultRadius * 2.25, 0.0);
	const FASCrowdSolverQueries Queries = MakeStaticQueries(IsWalkableAroundWall);
	TArray<FASCrowdSolverBody> RecoveryAlone = {MakeStandingBody(1, InvalidStart, InvalidStart)};
	Solve(RecoveryAlone, Settings, {}, Queries);
	TestTrue(TEXT("The walkable recovery endpoint is close enough to contact the neighbor"),
		IsWalkableAroundWall(RecoveryAlone[0].Position)
		&& FVector2D::Distance(RecoveryAlone[0].Position, NeighborStart) < 2.0 * DefaultRadius);

	TArray<FASCrowdSolverBody> Bodies = {
		MakeStandingBody(1, InvalidStart, InvalidStart),
		MakeStandingBody(2, NeighborStart, NeighborStart)
	};
	Solve(Bodies, Settings, {}, Queries);
	TestTrue(TEXT("Standing contact cannot rewind static recovery to the unwalkable start"),
		IsWalkableAroundWall(Bodies[0].Position));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdDenseContactTest,
	"AS.Mass.Crowd.Solver.DenseContact", SolverTestFlags)

bool FASMassCrowdDenseContactTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.SolverIterations = 1;
	const FVector2D Origin = FVector2D::ZeroVector;
	const FVector2D Near(-61.0, 0.0);
	const FVector2D Far(-62.0, 0.0);
	TArray<FASCrowdSolverBody> OneNeighbor = {MakeBody(1, Origin, Origin), MakeBody(2, Near, Near)};
	OneNeighbor[1].bObstacleExempt = true;
	TArray<FASCrowdSolverBody> TwoNeighbors = OneNeighbor;
	TwoNeighbors.Add(MakeBody(3, Far, Far));
	TwoNeighbors[2].bObstacleExempt = true;

	Solve(OneNeighbor, Settings);
	const FASCrowdFrameStats Stats = Solve(TwoNeighbors, Settings);
	TestTrue(TEXT("The one body still moves out of its neighbor"),
		OneNeighbor[0].Position.X > PositionTolerance);
	TestTrue(TEXT("Two aligned contacts cannot push harder than the strongest contact"),
		TwoNeighbors[0].Position.Equals(OneNeighbor[0].Position, PositionTolerance));
	TestEqual(TEXT("The solver reports both monster contacts"), Stats.SolverPairs, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdFrontPriorityTest,
	"AS.Mass.Crowd.Solver.FrontPriority", SolverTestFlags)

bool FASMassCrowdFrontPriorityTest::RunTest(const FString& Parameters)
{
	const FVector2D Front(26.0, 0.0);
	const FVector2D Back(-26.0, 0.0);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Front, Front), MakeBody(2, Back, Back)};
	for (FASCrowdSolverBody& Body : Bodies)
	{
		Body.bFlow = true;
		Body.FlowDirection = FVector2D(1.0, 0.0);
	}
	Solve(Bodies, MakeSolverSettings());

	const double FrontShift = FVector2D::Distance(Bodies[0].Position, Front);
	const double BackShift = FVector2D::Distance(Bodies[1].Position, Back);
	if (!TestTrue(TEXT("The rear body is displaced"), BackShift > PositionTolerance))
	{
		return false;
	}
	return TestTrue(FString::Printf(TEXT("Front/rear displacement ratio %.5f is within 0.01 of 1/3"), FrontShift / BackShift),
		FMath::IsNearlyEqual(FrontShift / BackShift, 1.0 / 3.0, 0.01));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverSideBySidePriorityTest,
	"AS.Mass.Crowd.Solver.SolverSideBySidePriority", SolverTestFlags)

bool FASMassCrowdSolverSideBySidePriorityTest::RunTest(const FString& Parameters)
{
	const FVector2D NearWall(0.0, -26.0);
	const FVector2D AwayFromWall(0.0, 26.0);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, NearWall, NearWall), MakeBody(2, AwayFromWall, AwayFromWall)};
	for (FASCrowdSolverBody& Body : Bodies)
	{
		Body.bFlow = true;
		Body.FlowDirection = FVector2D(1.0, 0.0);
	}
	FASCrowdSolverQueries Queries;
	Queries.SampleTimeToGoal = [](const FASCrowdSolverBody&, const FVector2D& Position) -> TOptional<float>
	{
		return Position.Y < 0.0 ? 1.5f : 1.0f;
	};
	Solve(Bodies, MakeSolverSettings(), {}, Queries);

	const double NearWallShift = FVector2D::Distance(Bodies[0].Position, NearWall);
	const double AwayFromWallShift = FVector2D::Distance(Bodies[1].Position, AwayFromWall);
	TestTrue(TEXT("Both side-by-side bodies are displaced"),
		NearWallShift > PositionTolerance && AwayFromWallShift > PositionTolerance);
	return TestTrue(FString::Printf(TEXT("Side-by-side displacements %.4f and %.4f cm are within 5%% despite a 0.5s wall cost"),
		NearWallShift, AwayFromWallShift), FMath::Abs(NearWallShift - AwayFromWallShift) <= 0.05 * AwayFromWallShift);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdLockedPairSeparationTest,
	"AS.Mass.Crowd.Solver.LockedPairSeparation", SolverTestFlags)

bool FASMassCrowdLockedPairSeparationTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.SolverIterations = 1;
	const FVector2D Left(-26.0, 0.0);
	const FVector2D Right(26.0, 0.0);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Left, Left), MakeBody(2, Right, Right)};
	Bodies[0].bPairFixed = true;
	Bodies[1].bPairFixed = true;
	Bodies[0].bFlow = Bodies[1].bFlow = true;
	Bodies[0].FlowDirection = Bodies[1].FlowDirection = FVector2D(1.0, 0.0);

	// One iteration resolves 80% of the 20 cm overlap. Both locked bodies receive half.
	Solve(Bodies, Settings);
	TestTrue(TEXT("The first locked monster moves 8 cm away from its locked peer"),
		Bodies[0].Position.Equals(FVector2D(-34.0, 0.0), PositionTolerance));
	TestTrue(TEXT("The second locked monster receives the same correction despite Flow priority"),
		Bodies[1].Position.Equals(FVector2D(34.0, 0.0), PositionTolerance));

	Bodies[1].bPairFixed = false;
	Solve(Bodies, Settings);
	TestTrue(TEXT("A free neighbor cannot move a locked monster"), Bodies[0].Position.Equals(Left, PositionTolerance));
	TestTrue(TEXT("The free monster receives the full correction against a locked monster"),
		Bodies[1].Position.Equals(FVector2D(42.0, 0.0), PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdLockedPairAgainstPlayerTest,
	"AS.Mass.Crowd.Solver.LockedPairAgainstPlayer", SolverTestFlags)

bool FASMassCrowdLockedPairAgainstPlayerTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.SolverIterations = 1;
	const FVector2D Monster(-26.0, 0.0);
	const FVector2D Player(26.0, 0.0);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Monster, Monster), MakeBody(2, Player, Player)};
	Bodies[0].bPairFixed = true;
	Bodies[1].bPlayer = true;
	Bodies[1].bPairFixed = true;
	Bodies[1].bObstacleExempt = true;
	Bodies[1].bReportStats = false;

	Solve(Bodies, Settings);
	TestTrue(TEXT("The locked monster receives the full correction against a player"),
		Bodies[0].Position.Equals(FVector2D(-42.0, 0.0), PositionTolerance));
	TestTrue(TEXT("The player remains fixed"), Bodies[1].Position.Equals(Player, PositionTolerance));

	Bodies[0].bObstacleExempt = true;
	Solve(Bodies, Settings);
	TestTrue(TEXT("An exempt monster keeps its proposal even when touching a player"),
		Bodies[0].Position.Equals(Monster, PositionTolerance));
	TestTrue(TEXT("The player remains fixed when touching an exempt monster"),
		Bodies[1].Position.Equals(Player, PositionTolerance));

	Bodies[1] = MakeBody(2, Player, Player);
	Solve(Bodies, Settings);
	TestTrue(TEXT("An exempt monster stays fixed against a free monster"),
		Bodies[0].Position.Equals(Monster, PositionTolerance));
	TestTrue(TEXT("The free monster still separates from the exempt monster"),
		Bodies[1].Position.Equals(FVector2D(42.0, 0.0), PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdStandingReservationTest,
	"AS.Mass.Crowd.Solver.StandingReservation", SolverTestFlags)

bool FASMassCrowdStandingReservationTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FVector2D Origin = FVector2D::ZeroVector;
	const FVector2D Contact(-2.0 * DefaultRadius, 0.0);
	const FVector2D Outside = Contact * 2.0;
	FASCrowdSolverBody Reservation = MakeBody(2, Origin, -Contact);
	Reservation.Height = 2.0f * DefaultRadius;
	Reservation.bStandingReservation = true;
	const ASMassMonsterBodyCollision::FBody ReservedSpace[] = {{FVector::ZeroVector, Reservation.Radius, Reservation.Height}};
	FASCrowdSolverBody Mover = MakeBody(1, Outside, -Outside);
	Mover.Height = Reservation.Height;

	TArray<FASCrowdSolverBody> Bodies = {Mover, Reservation};
	const FASCrowdFrameStats Incoming = Solve(Bodies, Settings, {}, {}, true, {}, ReservedSpace);
	TestTrue(TEXT("A new approach stops at the full standing radius"),
		Bodies[0].bBodyContact && Bodies[0].Position.Equals(Contact, PositionTolerance));
	TestTrue(TEXT("The reservation stays fixed"), Bodies[1].Position.Equals(Origin, PositionTolerance));
	TestEqual(TEXT("The reservation applies no crowd separation push"), Incoming.SolverPairs, 0);

	Mover.Start = Contact * 0.5;
	Mover.Proposed = Outside;
	Bodies = {Mover, Reservation};
	Solve(Bodies, Settings, {}, {}, true, {}, ReservedSpace);
	TestTrue(TEXT("A body already overlapping can move out"),
		Bodies[0].Position.Equals(Outside, PositionTolerance));

	Mover.Start = Outside;
	Mover.Proposed = -Outside;
	Mover.Z = Reservation.Z + Reservation.Height;
	Bodies = {Mover, Reservation};
	Solve(Bodies, Settings, {}, {}, true, {}, ReservedSpace);
	TestTrue(TEXT("An approach above the reserved height stays clear"),
		Bodies[0].Position.Equals(-Outside, PositionTolerance));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdExcessOverlapThresholdTest,
	"AS.Mass.Crowd.Solver.ExcessOverlapThreshold", SolverTestFlags)

bool FASMassCrowdExcessOverlapThresholdTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	// Keep the proposed positions to isolate measurement from correction.
	Settings.SolverIterations = 0;
	const FVector2D Origin = FVector2D::ZeroVector;
	const FVector2D AtLimit(64.0, 0.0);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Origin, Origin), MakeBody(2, AtLimit, AtLimit)};
	TestEqual(TEXT("Equality at the 8 cm excess allowance does not count"), Solve(Bodies, Settings).ExcessOverlap.AgentSeconds, 0.0);

	const FVector2D InsideLimit(63.99, 0.0);
	Bodies[1] = MakeBody(2, InsideLimit, InsideLimit);
	TestTrue(TEXT("Both monsters count just inside the 64 cm distance threshold"),
		FMath::IsNearlyEqual(Solve(Bodies, Settings).ExcessOverlap.AgentSeconds, 2.0 * DeltaTime));

	const FVector2D SqueezedAllowed(54.0, 0.0);
	Bodies[1] = MakeBody(2, SqueezedAllowed, SqueezedAllowed);
	Bodies[0].PairRadius = Bodies[1].PairRadius = 32.0f;
	const FASCrowdFrameStats AllowedStats = Solve(Bodies, Settings);
	TestEqual(TEXT("Allowed squeezed contact does not count as excess"), AllowedStats.ExcessOverlap.AgentSeconds, 0.0);
	TestTrue(TEXT("The raw overlap diagnostic still uses the uncompressed radius"), AllowedStats.MaxOverlapFraction > 0.2f);

	const FVector2D SqueezedViolation(50.4, 0.0);
	Bodies[1].Start = Bodies[1].Proposed = SqueezedViolation;
	TestTrue(TEXT("The tolerance also uses compressed radii, giving a 51.2 cm threshold"),
		FMath::IsNearlyEqual(Solve(Bodies, Settings).ExcessOverlap.AgentSeconds, 2.0 * DeltaTime));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdExcessOverlapBreakdownTest,
	"AS.Mass.Crowd.Solver.ExcessOverlapBreakdown", SolverTestFlags)

bool FASMassCrowdExcessOverlapBreakdownTest::RunTest(const FString& Parameters)
{
	UASMassCrowdSettings& Settings = MakeSolverSettings();
	Settings.SolverIterations = 0;
	TArray<FASCrowdSolverBody> Bodies;
	for (const double X : {0.0, 20.0, 30.0, 599.0, 600.0, 601.0})
	{
		const FVector2D Position(X, 0.0);
		Bodies.Add(MakeBody(Bodies.Num() + 1, Position, Position));
	}
	Bodies[0].bPlayer = true;
	Bodies[0].bPairFixed = true;
	Bodies[0].bObstacleExempt = true;
	Bodies[0].bReportStats = false;
	Bodies[4].bPairFixed = Bodies[5].bPairFixed = true;
	Bodies[4].Start = FVector2D(650.0, 0.0);

	const FVector2D PlayerLocations[] = {FVector2D(-2000.0, 0.0), FVector2D::ZeroVector};
	const FASCrowdFrameStats Stats = Solve(Bodies, Settings, {}, {}, true, PlayerLocations);
	const FASCrowdOverlapStats& Overlap = Stats.ExcessOverlap;
	TestTrue(TEXT("Five monsters count once overall even with several overlapping neighbors"),
		FMath::IsNearlyEqual(Overlap.AgentSeconds, 5.0 * DeltaTime));
	TestTrue(TEXT("The final position on the 600 cm boundary is near if any player is within range"),
		FMath::IsNearlyEqual(Overlap.NearPlayerAgentSeconds, 4.0 * DeltaTime));
	TestTrue(TEXT("The monster 601 cm from the nearest player counts as far"),
		FMath::IsNearlyEqual(Overlap.FarFromPlayersAgentSeconds, 1.0 * DeltaTime));
	const auto CheckPair = [this, &Overlap](const TCHAR* Label, EASCrowdOverlapPair Pair, int32 Near, int32 Far)
	{
		const int32 Index = static_cast<int32>(Pair);
		TestTrue(Label, FMath::IsNearlyEqual(Overlap.NearByPair[Index], static_cast<double>(Near) * DeltaTime)
			&& FMath::IsNearlyEqual(Overlap.FarByPair[Index], static_cast<double>(Far) * DeltaTime));
	};
	CheckPair(TEXT("Free/free counts the two monsters near a player"), EASCrowdOverlapPair::FreeFree, 2, 0);
	CheckPair(TEXT("Free/fixed counts each endpoint at most once in its proximity bucket"), EASCrowdOverlapPair::FreeFixed, 2, 1);
	CheckPair(TEXT("Fixed/fixed endpoints fall on opposite sides of the boundary"), EASCrowdOverlapPair::FixedFixed, 1, 1);
	CheckPair(TEXT("Monster/player counts only the two monsters"), EASCrowdOverlapPair::MonsterPlayer, 2, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdOrderIndependenceTest,
	"AS.Mass.Crowd.Solver.OrderIndependence", SolverTestFlags)

bool FASMassCrowdOrderIndependenceTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FVector2D A(15.0, 16.0);
	const FVector2D B(36.0, 50.0);
	const FVector2D C(40.0, -40.0);
	const FVector2D D(-30.0, -25.0);
	TArray<FASCrowdSolverBody> Ordered = {
		MakeBody(1, A, A), MakeBody(2, A, A), MakeBody(3, B, B), MakeBody(4, C, C), MakeBody(5, D, D)
	};
	Ordered[2].bPairFixed = true;
	TArray<FASCrowdSolverBody> Shuffled = {Ordered[3], Ordered[1], Ordered[4], Ordered[0], Ordered[2]};
	Solve(Ordered, Settings);
	Solve(Shuffled, Settings);
	for (const FASCrowdSolverBody& Expected : Ordered)
	{
		const FASCrowdSolverBody* Actual = Shuffled.FindByPredicate([&Expected](const FASCrowdSolverBody& Candidate)
		{
			return Candidate.StableId == Expected.StableId;
		});
		TestTrue(FString::Printf(TEXT("Body %llu stays within 0.001 cm after reordering"), Expected.StableId),
			Actual && FVector2D::Distance(Expected.Position, Actual->Position) <= PositionTolerance);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverBarricadeBlockTest,
	"AS.Mass.Crowd.Solver.SolverBarricadeBlock", SolverTestFlags)

bool FASMassCrowdSolverBarricadeBlockTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FASCrowdObstacle Barricades[] = {MakeBarricade()};
	TArray<FASCrowdSolverBody> Bodies;
	for (int32 Row = 0; Row < 6; ++Row)
	{
		for (int32 Column = 0; Column < 5; ++Column)
		{
			const FVector2D Start(-64.0 - Row * 44.0, (Column - 2) * 42.0);
			Bodies.Add(MakeBody(Bodies.Num() + 1, Start, Start, 20.0f));
		}
	}

	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		for (FASCrowdSolverBody& Body : Bodies)
		{
			Body.Start = Body.Position;
			Body.Proposed = Body.Start + FVector2D(10.0, 0.0);
		}
		Solve(Bodies, Settings, Barricades);
		for (const FASCrowdSolverBody& Body : Bodies)
		{
			if (Body.Position.ContainsNaN() || IsInsideBarricade(Barricades[0], Body))
			{
				AddError(FString::Printf(TEXT("Frame %d: body %llu has an invalid or obstructed position %s"),
					Frame + 1, Body.StableId, *Body.Position.ToString()));
				return false;
			}
		}
	}
	return TestTrue(TEXT("The front row moves forward under pressure"), Bodies[2].Position.X > -64.0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverNoTunnelTest,
	"AS.Mass.Crowd.Solver.SolverNoTunnel", SolverTestFlags)

bool FASMassCrowdSolverNoTunnelTest::RunTest(const FString& Parameters)
{
	const FQuat Rotation(FVector::UpVector, UE_DOUBLE_PI / 6.0);
	const FASCrowdObstacle Barricades[] = {MakeBarricade(Rotation)};
	const FVector2D Heading(Rotation.GetAxisX());
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Heading * -40.0, Heading * 40.0, 10.0f)};
	Solve(Bodies, MakeSolverSettings(), Barricades);

	const double Entry = -Barricades[0].BoxHalfExtent.X - (Bodies[0].Radius + Padding);
	const double Actual = FVector2D::DotProduct(Bodies[0].Position, Heading);
	TestTrue(TEXT("An 80 cm move stops on the entry side"), Actual <= Entry - 1.0 + PositionTolerance);
	TestTrue(TEXT("The body advances almost to the entrance"), Actual > -40.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverPlacedOnBodiesTest,
	"AS.Mass.Crowd.Solver.SolverPlacedOnBodies", SolverTestFlags)

bool FASMassCrowdSolverPlacedOnBodiesTest::RunTest(const FString& Parameters)
{
	const FASCrowdObstacle Barricades[] = {MakeBarricade()};
	TArray<FASCrowdSolverBody> Bodies;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		const FVector2D Start(0.0, (Index - 2) * 40.0);
		Bodies.Add(MakeBody(Index + 1, Start, Start, 15.0f));
		Bodies.Last().bPairFixed = (Index == 1 || Index == 3);
	}
	Bodies[2].bFlow = true;
	FASCrowdSolverQueries Queries;
	Queries.SampleTimeToGoal = [](const FASCrowdSolverBody&, const FVector2D& End) -> TOptional<float>
	{
		return End.X > 0.0 ? 1.0f : 2.0f;
	};
	const FASCrowdFrameStats Stats = Solve(Bodies, MakeSolverSettings(), Barricades, Queries);
	for (const FASCrowdSolverBody& Body : Bodies)
	{
		TestFalse(FString::Printf(TEXT("Body %llu is outside the live barricade in the placement frame"), Body.StableId),
			IsInsideBarricade(Barricades[0], Body));
	}
	TestTrue(TEXT("The central Flow body takes the equally close face with lower TimeToGoal"), Bodies[2].Position.X > 0.0);
	TestEqual(TEXT("No penetrations remain after placement"), Stats.ObstaclePenetrations, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverWallTunnelTest,
	"AS.Mass.Crowd.Solver.SolverWallTunnelFromStart", SolverTestFlags)

bool FASMassCrowdSolverWallTunnelTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FASCrowdSolverQueries Queries = MakeStaticQueries(IsWalkableAroundWall);
	for (const bool bWithPair : {false, true})
	{
		TArray<FASCrowdSolverBody> Bodies = MakeWallCrossingBodies(bWithPair);
		const FASCrowdFrameStats Stats = Solve(Bodies, Settings, {}, Queries);
		const FVector2D& Position = Bodies[0].Position;
		TestTrue(bWithPair ? TEXT("Paired body is clipped before the wall") : TEXT("Single body is clipped before the wall"),
			Position.X >= Bodies[0].Start.X && Position.X < 0.0 && Bodies[0].bStaticContact);
		TestEqual(TEXT("The wall query saw the scenario's expected pair contact"), Stats.SolverPairs > 0, bWithPair);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverWallSlideTest,
	"AS.Mass.Crowd.Solver.SolverWallSlide", SolverTestFlags)

bool FASMassCrowdSolverWallSlideTest::RunTest(const FString& Parameters)
{
	const FVector2D Start(-1.0, 0.0);
	const double MoveLengthCm = 40.0;
	const double AngleFromWall = UE_DOUBLE_PI / 6.0;
	const FVector2D ProposedMove(FMath::Sin(AngleFromWall) * MoveLengthCm, FMath::Cos(AngleFromWall) * MoveLengthCm);
	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Start, Start + ProposedMove)};
	const FASCrowdFrameStats Stats = Solve(Bodies, MakeSolverSettings(), {}, MakeStaticQueries(IsWalkableAroundWall));

	TestTrue(TEXT("The body remains on the original side of the wall"), Bodies[0].Position.X < 0.0);
	TestEqual(TEXT("There are no static walkability violations"), Stats.StaticViolationAgentFrames, 0);
	const double ParallelTravel = Bodies[0].Position.Y - Start.Y;
	return TestTrue(FString::Printf(TEXT("The body slides %.4f of %.4f cm along the wall"), ParallelTravel, ProposedMove.Y),
		ParallelTravel >= 0.8 * ProposedMove.Y);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverRuleOrderTest,
	"AS.Mass.Crowd.Solver.SolverRuleOrder", SolverTestFlags)

bool FASMassCrowdSolverRuleOrderTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FASCrowdSolverQueries Queries = MakeStaticQueries(IsWalkableAroundWall);
	const TArray<FASCrowdSolverBody> Original = MakeWallCrossingBodies(true);
	TArray<FASCrowdSolverBody> Capped = Original;
	TArray<FASCrowdSolverBody> Uncapped = Original;
	Solve(Capped, Settings);
	Solve(Uncapped, Settings, {}, {}, false);
	TestTrue(TEXT("Without the wall, the limit changes the accumulated pair correction"),
		Uncapped[0].Position.X > Capped[0].Position.X + 1.0);

	Capped = Original;
	Uncapped = Original;
	Solve(Capped, Settings, {}, Queries);
	Solve(Uncapped, Settings, {}, Queries, false);
	TestTrue(TEXT("The final wall constraint applies with or without the pair limit"),
		Capped[0].Position.X < 0.0 && Uncapped[0].Position.X < 0.0
			&& Capped[0].bStaticContact && Uncapped[0].bStaticContact);
	// Sampling at half a cell and bisecting four times can differ by up to 1/32 of a cell.
	return TestTrue(TEXT("The wall clip ends at the same boundary within the four-bisection resolution"),
		FVector2D::Distance(Capped[0].Position, Uncapped[0].Position) <= CellSize / 32.0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdSolverObstacleAgainstWallTest,
	"AS.Mass.Crowd.Solver.SolverObstacleAgainstWall", SolverTestFlags)

bool FASMassCrowdSolverObstacleAgainstWallTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FASCrowdObstacle Barricades[] = {MakeBarricade()};
	const FVector2D Start(-45.0, 0.0);
	const auto OpenSide = [](const FVector2D& Position) { return Position.X >= -CellSize; };
	const auto TrappedGap = [](const FVector2D& Position)
	{
		return Position.X >= -CellSize && Position.X < 0.0 && FMath::Abs(Position.Y) < CellSize;
	};

	TArray<FASCrowdSolverBody> Bodies = {MakeBody(1, Start, Start)};
	const FASCrowdFrameStats OpenStats = Solve(Bodies, Settings, Barricades, MakeStaticQueries(OpenSide));
	TestTrue(TEXT("With an open opposite face, the body goes there and clears the barricade"),
		Bodies[0].Position.X > 0.0 && OpenSide(Bodies[0].Position) && !IsInsideBarricade(Barricades[0], Bodies[0]));
	TestEqual(TEXT("The opposite face leaves no unresolved overlap"), OpenStats.UnresolvedObstacleOverlapAgentFrames, 0);

	Bodies[0] = MakeBody(1, Start, Start);
	const FASCrowdFrameStats TrappedStats = Solve(Bodies, Settings, Barricades, MakeStaticQueries(TrappedGap));
	TestTrue(TEXT("With every face blocked, the body remains in the walkable gap"),
		TrappedGap(Bodies[0].Position) && IsInsideBarricade(Barricades[0], Bodies[0]));
	TestEqual(TEXT("The trapped overlap is counted"), TrappedStats.UnresolvedObstacleOverlapAgentFrames, 1);
	TestEqual(TEXT("The trapped overlap does not count as a penetration"), TrappedStats.ObstaclePenetrations, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdExemptBodyInsideObstacleTest,
	"AS.Mass.Crowd.Solver.ExemptBodyInsideObstacle", SolverTestFlags)

bool FASMassCrowdExemptBodyInsideObstacleTest::RunTest(const FString& Parameters)
{
	const UASMassCrowdSettings& Settings = MakeSolverSettings();
	const FASCrowdObstacle Barricades[] = {MakeBarricade()};
	const FVector2D StartActiveControl(0.0, -35.0);
	const FVector2D ProposedActiveControl(0.0, -45.0);
	const FVector2D StartMeleeLock(0.0, 35.0);
	TArray<FASCrowdSolverBody> Bodies = {
		MakeBody(1, StartActiveControl, ProposedActiveControl, 20.0f),
		MakeBody(2, StartMeleeLock, StartMeleeLock, 20.0f)
	};
	Bodies[0].bPairFixed = true;
	Bodies[0].bObstacleExempt = true;
	Bodies[1].bPairFixed = true;
	const FASCrowdFrameStats FirstFrame = Solve(Bodies, Settings, Barricades);
	TestTrue(TEXT("An external hit control keeps its proposed position while exempt"),
		Bodies[0].Position.Equals(ProposedActiveControl, PositionTolerance));
	TestFalse(TEXT("A melee-locked body clears the obstacle that same frame"), IsInsideBarricade(Barricades[0], Bodies[1]));
	TestEqual(TEXT("The solver counts the controller-held body as exempt"), FirstFrame.ExemptInsideObstacleAgentFrames, 1);

	Bodies[0] = MakeBody(1, Bodies[0].Position, Bodies[0].Position, 20.0f);
	Bodies[1] = MakeBody(2, Bodies[1].Position, Bodies[1].Position, 20.0f);
	Bodies[1].bPairFixed = true;
	const FASCrowdFrameStats ReleasedFrame = Solve(Bodies, Settings, Barricades);
	TestFalse(TEXT("The formerly exempt body clears the obstacle in its first enabled frame"),
		IsInsideBarricade(Barricades[0], Bodies[0]));
	TestEqual(TEXT("Exempt metrics clear when the external controller releases the body"),
		ReleasedFrame.ExemptInsideObstacleAgentFrames, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdFlowArrivalSetsBlockingTest,
	"AS.Mass.Crowd.Solver.FlowArrivalSetsBlocking", SolverTestFlags)

bool FASMassCrowdFlowArrivalSetsBlockingTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient game world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());

	UASMassCrowdFieldSubsystem* Fields = World->GetSubsystem<UASMassCrowdFieldSubsystem>();
	UASMonsterTargetSubsystem* Targets = World->GetSubsystem<UASMonsterTargetSubsystem>();
	if (!TestNotNull(TEXT("Crowd field subsystem"), Fields) || !TestNotNull(TEXT("Monster target registry"), Targets))
	{
		return false;
	}

	const UASMassCrowdSettings& Settings = *GetDefault<UASMassCrowdSettings>();
	const double FieldCellSize = Settings.CellSize;
	const FVector2D Position(FieldCellSize * 0.5, FieldCellSize * 0.5);
	const FVector2D Probe = Position + FVector2D(DefaultRadius + Settings.BarricadeProbeCm, 0.0);
	AASMonsterDamageableTargetProbe* Actor = World->SpawnActor<AASMonsterDamageableTargetProbe>(
		FVector(Probe, 0.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Live damageable obstacle actor"), Actor))
	{
		return false;
	}
	UASMonsterTargetableComponent* Targetable = Actor->FindComponentByClass<UASMonsterTargetableComponent>();
	if (!TestNotNull(TEXT("Obstacle targetable component"), Targetable))
	{
		return false;
	}
	const FASTargetHandle Blocking = Targets->RegisterTarget(*Targetable);
	if (!TestTrue(TEXT("Obstacle receives a target handle"), Blocking.IsValid()))
	{
		return false;
	}
	FASTargetSnapshot Snapshot;
	if (!TestTrue(TEXT("Registered obstacle is alive and attackable"),
		Targets->ResolveTarget(Blocking, Snapshot) && Snapshot.bAlive && Snapshot.bAttackable))
	{
		return false;
	}

	FASTargetHandle ChaseTarget;
	ChaseTarget.Id = Blocking.Id + 1;
	ChaseTarget.Generation = 1;
	TSharedPtr<FASCrowdField> Field = MakeShared<FASCrowdField>();
	Field->Target = ChaseTarget;
	const int32 HalfWindow = FMath::CeilToInt(
		(FMath::Max(Settings.FlowEnterMarginCm, Settings.FlowExitMarginCm) + Probe.X) / FieldCellSize) + 2;
	Field->Window = {FIntPoint(-HalfWindow, -HalfWindow), HalfWindow * 2 + 1};
	const int32 CellCount = FMath::Square(Field->Window.Size);
	Field->Walkable.Init(true, CellCount);
	Field->TimeToGoal.Init(1.0f, CellCount);
	Field->Direction.Init(FVector2f(1.0f, 0.0f), CellCount);
	FASCrowdObstacle Barricade = MakeBarricade();
	Barricade.Center = Probe;
	FASMassCrowdFlowArrivalTestProbe::SetState(*Fields, Field, Blocking, &Barricade);

	FASMassMonsterTargetFragment Target;
	Target.PrimaryTarget = ChaseTarget;
	TestTrue(TEXT("The near chase is inside Flow's blocking range"),
		ASMassCrowd::IsInsideFlowWindow(*Fields, FVector(Position, 0.0), ChaseTarget, false));
	const FVector2D OutsideWindow = Position + FVector2D(Field->Window.Size * FieldCellSize, 0.0);
	TestFalse(TEXT("A chase outside the Field keeps NavMesh blocking rules"),
		ASMassCrowd::IsInsideFlowWindow(*Fields, FVector(OutsideWindow, 0.0), ChaseTarget, false));

	const double ContactDistance = DefaultRadius + GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding()
		+ 10.0;
	const FVector2D OutsideCorner = Probe + Barricade.BoxHalfExtent + FVector2D(0.8 * ContactDistance);
	TestFalse(TEXT("A center beyond the actual OBB contact radius does not select the blocker"),
		ASMassCrowd::TrySelectFlowContactBlocker(*Fields, FVector(OutsideCorner, 0.0), DefaultRadius, Target, *World));
	const FVector2D Contact = Probe - FVector2D(Barricade.BoxHalfExtent.X + ContactDistance - 1.0, 0.0);
	TestTrue(TEXT("A stationary center in contact with the live obstacle can select it"),
		ASMassCrowd::TrySelectFlowContactBlocker(*Fields, FVector(Contact, 0.0), DefaultRadius, Target, *World));
	TestTrue(TEXT("Contact selects the exact obstacle as a Flow blocker"),
		Target.BlockingTarget == Blocking && Target.HasFlowBlockingTarget());
	Target.ClearBlockingTarget();

	FASMassMonsterCrowdFragment Crowd;
	FMassMoveTargetFragment MoveTarget;
	Crowd.bFlowActive = true;
	Crowd.FieldTarget = ChaseTarget;
	const ASMassCrowd::EFlowResult LiveResult = ASMassCrowd::TryApplyFlowMove(*Fields, FVector(Position, 0.0),
		DeltaTime, 200.0f, DefaultRadius, true, ChaseTarget, Target, Crowd, MoveTarget, *World);
	TestTrue(TEXT("The live obstacle sets the exact BlockingTarget and exits Flow"),
		LiveResult == ASMassCrowd::EFlowResult::Exited && Target.BlockingTarget == Blocking
			&& Target.HasFlowBlockingTarget() && !Crowd.bFlowActive);
	TestTrue(TEXT("The target location comes from the live actor"), Target.CachedBlockingTargetLocation.Equals(Actor->GetActorLocation()));

	Target.ClearBlockingTarget();
	FASMassCrowdFlowArrivalTestProbe::SetState(*Fields, nullptr, Blocking, nullptr);
	Crowd.bFlowActive = true;
	Crowd.FieldTarget = ChaseTarget;
	const ASMassCrowd::EFlowResult StaleResult = ASMassCrowd::TryApplyFlowMove(*Fields, FVector(Position, 0.0),
		DeltaTime, 200.0f, DefaultRadius, true, ChaseTarget, Target, Crowd, MoveTarget, *World);
	TestTrue(TEXT("The previously built field is still published"), Fields->FindField(ChaseTarget).Get() == Field.Get());
	TestTrue(TEXT("Flow stays active without selecting the removed obstacle before a field rebuild"),
		StaleResult == ASMassCrowd::EFlowResult::Active && Crowd.bFlowActive && !Target.HasBlockingTarget());
	TestTrue(TEXT("Flow samples the field and issues a move without using its invalid-sample grace period"),
		Crowd.InvalidSampleSeconds == 0.0f && MoveTarget.GetCurrentAction() == EMassMovementAction::Move);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassCrowdBlockingTargetCommitTest,
	"AS.Mass.Crowd.Solver.BlockingTargetCommit", SolverTestFlags)

bool FASMassCrowdBlockingTargetCommitTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient game world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	// The deployable initializes its health and disables targeting until placement in BeginPlay.
	World->GetWorldSettings()->NotifyBeginPlay();

	UASMassCrowdFieldSubsystem* Fields = World->GetSubsystem<UASMassCrowdFieldSubsystem>();
	UASMonsterTargetSubsystem* Targets = World->GetSubsystem<UASMonsterTargetSubsystem>();
	if (!TestNotNull(TEXT("Crowd field subsystem"), Fields) || !TestNotNull(TEXT("Monster target registry"), Targets))
	{
		return false;
	}
	AASBarricadeActor* Barricade = World->SpawnActor<AASBarricadeActor>(FVector(0.0, 0.0, 60.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("The barricade spawned"), Barricade)
		|| !TestTrue(TEXT("The barricade is ready to place"), Barricade->PreparePlacement(100.0f, 0.0f)))
	{
		return false;
	}
	Barricade->FinishPlacement();
	const FASTargetHandle Blocking = Targets->FindTargetForActor(Barricade);
	if (!TestTrue(TEXT("The placed barricade activates"), Barricade->IsIntact())
		|| !TestTrue(TEXT("Placement registers the actual barricade"), Blocking.IsValid()))
	{
		return false;
	}
	FASTargetSnapshot Snapshot;
	FASCrowdObstacle Obstacle;
	if (!TestTrue(TEXT("The registered barricade is alive and can be attacked as a blocker"),
		Targets->ResolveTarget(Blocking, Snapshot) && Snapshot.bAlive && Snapshot.bAttackable
			&& ASHasAllTargetCapabilities(Snapshot.Capabilities, EASMonsterTargetCapability::BlockingTarget))
		|| !TestTrue(TEXT("The placed barricade supplies a blocking OBB"),
			UASMassMonsterActorSeparationProcessor::TryMakeObstacle(Snapshot, Obstacle) && Obstacle.bIsBox))
	{
		return false;
	}
	FASMassCrowdFlowArrivalTestProbe::SetState(*Fields, nullptr, Blocking, &Obstacle);

	constexpr double StallSeconds = 3.0;
	FASTargetHandle Primary = Blocking;
	++Primary.Id;
	FASTargetHandle NewPrimary = Primary;
	++NewPrimary.Id;
	FASMassMonsterTargetFragment Target;
	Target.SetPrimaryTarget(Primary);
	const double ContactOffset = Obstacle.BoxHalfExtent.X + DefaultRadius
		+ GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding();
	const FVector Contact(Obstacle.Center - FVector2D(ContactOffset, 0.0), 0.0);
	const auto SelectUponContact = [&]()
	{
		return ASMassCrowd::TrySelectFlowContactBlocker(*Fields, Contact, DefaultRadius, Target, *World)
			&& Target.BlockingTarget == Blocking && Target.HasFlowBlockingTarget();
	};

	if (!TestTrue(TEXT("Contact selects the barricade before an attack starts"), SelectUponContact()))
	{
		return false;
	}
	const double SelectedAt = Target.FlowBlockingTargetSelectedAt;
	Target.MarkBlockingAttackStarted(Primary);
	TestFalse(TEXT("An attack on another target does not commit this blocker"), Target.bStartedFlowBlockingAttack);
	TestFalse(TEXT("An unstarted blocker is retained just before the 3 second timeout"),
		ASMassCrowd::ReleaseStalledBlockingTarget(Target, SelectedAt + 2.99, StallSeconds));
	TestTrue(TEXT("An unstarted blocker releases at exactly 3 seconds"),
		ASMassCrowd::ReleaseStalledBlockingTarget(Target, SelectedAt + 3.0, StallSeconds));
	TestTrue(TEXT("Timeout restores the primary target and clears Flow provenance"),
		Target.GetActiveTarget() == Primary && !Target.HasFlowBlockingTarget());

	if (!TestTrue(TEXT("Contact can select the barricade again"), SelectUponContact()))
	{
		return false;
	}
	Target.SetPrimaryTarget(Primary);
	TestTrue(TEXT("Refreshing the same primary target leaves the blocker selected"), Target.BlockingTarget == Blocking);
	Target.SetPrimaryTarget(NewPrimary);
	TestTrue(TEXT("Changing the primary target releases the old blocker immediately"),
		Target.GetActiveTarget() == NewPrimary && !Target.HasFlowBlockingTarget());

	Target.BlockingTarget = Blocking;
	TestFalse(TEXT("The 3 second Flow timeout does not release a NavMesh blocker"),
		ASMassCrowd::ReleaseStalledBlockingTarget(Target, SelectedAt + 10.0, StallSeconds));
	Target.ClearBlockingTarget();
	if (!TestTrue(TEXT("A new contact selects the barricade for an attack"), SelectUponContact()))
	{
		return false;
	}
	FASMassMonsterCombatFragment Combat;
	const double AttackStart = Target.FlowBlockingTargetSelectedAt + 0.25;
	Combat.BeginAttack(EASMassMonsterAttackState::Windup, AttackStart, AttackStart + 0.25);
	Target.MarkBlockingAttackStarted(Blocking);
	TestTrue(TEXT("Beginning the attack commits the exact blocker"),
		Combat.AttackSequence == 1 && Target.bStartedFlowBlockingAttack);
	for (int32 Second = 1; Second <= 10; ++Second)
	{
		ASMassMonsterBehavior::RefreshBlockingTarget(*Targets, Target);
		TestFalse(TEXT("An attack has started so the stall timeout does not release it"),
			ASMassCrowd::ReleaseStalledBlockingTarget(Target, AttackStart + Second, StallSeconds));
		TestTrue(TEXT("The live blocker stays selected while the primary target is unchanged"), Target.BlockingTarget == Blocking);
	}

	const uint64 DestructionFrame = GFrameCounter;
	if (!TestTrue(TEXT("The live barricade is destroyed"), Barricade->Destroy()))
	{
		return false;
	}
	TestFalse(TEXT("Destruction unregisters the original barricade handle"), Targets->ResolveTarget(Blocking, Snapshot));
	ASMassMonsterBehavior::RefreshBlockingTarget(*Targets, Target);
	TestEqual(TEXT("Refreshing after destruction does not advance a frame"), GFrameCounter, DestructionFrame);
	TestTrue(TEXT("The blocker releases in the destruction frame and returns to the primary target"),
		Target.GetActiveTarget() == NewPrimary && !Target.HasFlowBlockingTarget() && !Target.bStartedFlowBlockingAttack);
	return true;
}
} // namespace ASMassCrowdSolverTests

#endif
