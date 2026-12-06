#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonBeamTrace.h"
#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace
{
	double GetRadialBeamYaw(const int32 OrbCount, const float InitialAngle, const int32 OrbIndex)
	{
		const FASPoisonOrbBeamGeometry Geometry = FASBossSpiderPoisonBeamTrace::OrbGeometry(
			FVector::ZeroVector, 0.0f, 0.0f, 0.0f, 0.0f, OrbCount, InitialAngle, OrbIndex);
		return Geometry.BeamDirection.Rotation().Yaw;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbInitialAngleTest,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Math.InitialAngle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbInitialAngleTest::RunTest(const FString& Parameters)
{
	const double ExpectedAngles[] = {45.0, 135.0, 225.0, 315.0};
	const int32 OrbCount = UE_ARRAY_COUNT(ExpectedAngles);
	const float InitialAngle = FASBossSpiderPoisonBeamTrace::InitialAngleDegrees(
		FVector::ZeroVector, FVector::ForwardVector, OrbCount);

	double NearestBeamOffset = 180.0;
	for (int32 OrbIndex = 0; OrbIndex < OrbCount; ++OrbIndex)
	{
		const double BeamYaw = GetRadialBeamYaw(OrbCount, InitialAngle, OrbIndex);
		TestEqual(FString::Printf(TEXT("Radial angle for orb %d"), OrbIndex),
			FRotator::ClampAxis(BeamYaw), ExpectedAngles[OrbIndex]);
		NearestBeamOffset = FMath::Min(NearestBeamOffset, FMath::Abs(BeamYaw));
	}
	TestEqual(TEXT("Closest beam is 45 degrees from the target yaw"), NearestBeamOffset, 45.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbInitialAngleN5Test,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Math.InitialAngleN5",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbInitialAngleN5Test::RunTest(const FString& Parameters)
{
	const int32 OrbCount = 5;
	const float InitialAngle = FASBossSpiderPoisonBeamTrace::InitialAngleDegrees(
		FVector::ZeroVector, FVector::ForwardVector, OrbCount);

	double NearestBeamOffset = 180.0;
	for (int32 OrbIndex = 0; OrbIndex < OrbCount; ++OrbIndex)
	{
		const double BeamYaw = GetRadialBeamYaw(OrbCount, InitialAngle, OrbIndex);
		NearestBeamOffset = FMath::Min(NearestBeamOffset, FMath::Abs(BeamYaw));
	}
	TestEqual(TEXT("Closest beam is 36 degrees from the target yaw"), NearestBeamOffset, 36.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbSignedSpeedTest,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Math.SignedSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbSignedSpeedTest::RunTest(const FString& Parameters)
{
	const FASBossSpiderPoisonOrbConfig Config;
	const auto SpeedAt = [&Config](const float Time, const float SpinSign, const float ReverseAt)
	{
		return FASBossSpiderPoisonBeamTrace::FireAngularVelocityDegrees(Time, SpinSign,
			Config.WindupYawRate, Config.FireYawRate, Config.YawRampTime, ReverseAt, Config.ReverseBlendTime);
	};
	const float RampMidpoint = Config.YawRampTime * 0.5f;
	TestEqual(TEXT("Ramp midpoint is halfway between windup and firing speed"),
		SpeedAt(RampMidpoint, 1.0f, 0.0f), (Config.WindupYawRate + Config.FireYawRate) * 0.5f);
	TestEqual(TEXT("Disabled reversal keeps the initial negative direction"),
		SpeedAt(Config.FireDuration, -1.0f, 0.0f), -Config.FireYawRate);

	const float ReverseAt = Config.YawRampTime + Config.ReverseBlendTime;
	TestEqual(TEXT("Reversal starts at the full firing speed"), SpeedAt(ReverseAt, 1.0f, ReverseAt), Config.FireYawRate);
	TestEqual(TEXT("The reverse blend passes through zero speed"),
		SpeedAt(ReverseAt + Config.ReverseBlendTime * 0.5f, 1.0f, ReverseAt), 0.0f);
	TestEqual(TEXT("The completed reverse blend has the opposite firing speed"),
		SpeedAt(ReverseAt + Config.ReverseBlendTime * 2.0f, 1.0f, ReverseAt), -Config.FireYawRate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbCorrosionPassCountTest,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Corrosion.PassCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbCorrosionPassCountTest::RunTest(const FString& Parameters)
{
	FASBossSpiderPoisonOrbConfig Config;
	Config.PiercePassCount = 2;
	const float Rearm = Config.PierceRearmTime;
	const float Tick = Rearm * 0.1f;
	FASPoisonCellCorrosion Cell;
	const auto Touch = [&Cell, &Config, Rearm](const int32 Beam, const double Now)
	{
		return FASBossSpiderPoisonBeamTrace::RegisterCorrosionTouch(Cell, Beam, Now, Rearm, Config.PiercePassCount);
	};
	TestFalse(TEXT("First beam pass does not pierce"), Touch(0, 0.0));
	TestFalse(TEXT("Continued contact of the same beam is the same pass"), Touch(0, Tick));
	TestFalse(TEXT("Same beam within rearm time is still the same pass"), Touch(0, Tick * 5.0));
	TestEqual(TEXT("One pass so far"), Cell.Passes, 1);
	TestTrue(TEXT("Second beam pierces"), Touch(1, Rearm * 3.0));
	TestFalse(TEXT("Further passes do not report another pierce"), Touch(2, Rearm * 6.0));
	TestEqual(TEXT("Three passes counted"), Cell.Passes, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbNegativeCellTest,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Corrosion.CellOfNegative",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbNegativeCellTest::RunTest(const FString& Parameters)
{
	const FASBossSpiderPoisonOrbConfig Config;
	const FIntPoint Cell = FASBossSpiderPoisonBeamTrace::CellOf(
		FVector(-0.5, -150.0, 0.0), Config.CorrosionCellSize);
	TestEqual(TEXT("X uses floor instead of rounding toward zero"), Cell.X, -1);
	TestEqual(TEXT("Y uses floor instead of rounding toward zero"), Cell.Y, -2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASBossSpiderPoisonOrbTracePierceTest,
	"ApocalypseSurvival.BossSpider.PoisonOrb.Trace.Pierce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASBossSpiderPoisonOrbTracePierceTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT { World->DestroyWorld(false); };

	FASPoisonBeamTraceParams TraceParams;
	TraceParams.World = World;
	TraceParams.Direction = FVector::ForwardVector;
	TSet<FIntPoint> PiercedCells;
	TraceParams.PiercedCells = &PiercedCells;

	const FVector WallCenter(TraceParams.CellSize * 2.5, 0.0, 0.0);
	const FVector WallHalfExtent(20.0, TraceParams.Width, TraceParams.Width);
	AActor* WallActor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Test wall actor"), WallActor))
	{
		return false;
	}

	UBoxComponent* Wall = NewObject<UBoxComponent>(WallActor);
	WallActor->SetRootComponent(Wall);
	Wall->SetBoxExtent(WallHalfExtent, false);
	Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Wall->SetCollisionObjectType(ECC_WorldStatic);
	Wall->SetCollisionResponseToAllChannels(ECR_Block);
	Wall->SetWorldLocation(WallCenter);
	Wall->RegisterComponent();

	FASPoisonBeamTraceResult Result;
	const FASBossSpiderPoisonOrbConfig Config;
	const float FullLength = TraceParams.MaxLength;
	const double EarlyFireTime = Config.BeamExtendTime * (WallCenter.X - WallHalfExtent.X) / (2.0 * FullLength);
	TraceParams.MaxLength = FASBossSpiderPoisonBeamTrace::FiringRange(FullLength, EarlyFireTime, Config.BeamExtendTime);
	FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, Result);
	TestFalse(TEXT("An extending beam cannot hit a wall beyond its tip"), Result.bBlocked);
	TestFalse(TEXT("An extending beam has no impact surface before reaching the wall"), Result.ImpactSurface.IsValid());

	TraceParams.MaxLength = FASBossSpiderPoisonBeamTrace::FiringRange(FullLength, Config.BeamExtendTime, Config.BeamExtendTime);
	FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, Result);
	if (!TestTrue(TEXT("The intact wall blocks the beam"), Result.bBlocked))
	{
		return false;
	}
	TestTrue(TEXT("Intact wall shortens beam range"), Result.Length < TraceParams.MaxLength);
	TestEqual(TEXT("The intact wall produces no pierce record"), Result.Pierces.Num(), 0);
	TestTrue(TEXT("A blocker provides a verified impact surface for cosmetic effects"),
		Result.ImpactSurface.Component.Get() == Wall);

	const FIntPoint ImpactCell = Result.ImpactCell;
	PiercedCells.Add(ImpactCell);
	FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, Result);
	TestFalse(TEXT("The pierced wall lets the beam continue"), Result.bBlocked);
	TestEqual(TEXT("The pierced beam reaches maximum range"), Result.Length, TraceParams.MaxLength);
	if (!TestEqual(TEXT("Exactly one wall was pierced"), Result.Pierces.Num(), 1))
	{
		return false;
	}
	const FASPoisonBeamPierce& Pierce = Result.Pierces[0];
	TestTrue(TEXT("The pierce retains the impact cell"), Pierce.Cell == ImpactCell);
	TestEqual(TEXT("The exit is on the far wall face"), Pierce.ExitPoint.X, WallCenter.X + WallHalfExtent.X, 0.1);
	TestEqual(TEXT("The exit normal faces away from the beam start"), Pierce.ExitNormal, FVector::ForwardVector);
	TestTrue(TEXT("The pierced wall has verified entry and exit surfaces"),
		Pierce.EntrySurface.Component.Get() == Wall && Pierce.ExitSurface == Pierce.EntrySurface);

	TraceParams.ExitProbeLength = WallHalfExtent.X;
	FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, Result);
	TestFalse(TEXT("The short probe keeps the existing gameplay pierce behavior"), Result.bBlocked);
	if (TestEqual(TEXT("The short probe still returns a gameplay pierce record"), Result.Pierces.Num(), 1))
	{
		TestTrue(TEXT("The short probe still has a real entry"), Result.Pierces[0].EntrySurface.IsValid());
		TestFalse(TEXT("A probe inside the wall provides no visual exit"), Result.Pierces[0].ExitSurface.IsValid());
	}

	TraceParams.Start = FVector(0.0, WallHalfExtent.Y + TraceParams.Width, 0.0);
	FASBossSpiderPoisonBeamTrace::TraceBeam(TraceParams, Result);
	TestFalse(TEXT("A missed wall provides no visual impact surface"), Result.ImpactSurface.IsValid());
	return true;
}

#endif
