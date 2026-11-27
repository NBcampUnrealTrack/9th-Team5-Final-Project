#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"

#include <cfloat>

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

#include <cmath>
#endif

bool ASMassMonsterBodyCollision::FindContact(const FBody& Mover, const FVector& Delta, const FBody& Blocker,
	double& InOutTime, FVector& OutNormal, bool bUseTangentRoundoffTolerance)
{
	const FVector Offset(Mover.Base.X - Blocker.Base.X, Mover.Base.Y - Blocker.Base.Y, 0.0);
	const double ApproachX = Offset.X * Delta.X;
	const double ApproachY = Offset.Y * Delta.Y;
	const double Approach = ApproachX + ApproachY;
	const double TravelSquared = Delta.SizeSquared2D();
	if (TravelSquared <= UE_SMALL_NUMBER)
	{
		return false;
	}

	const double Radius = Mover.Radius + Blocker.Radius;
	const double ClearanceSquared = Offset.SizeSquared() - FMath::Square(Radius);
	const double VerticalMin = Blocker.Base.Z - Mover.Base.Z - Mover.Height;
	const double VerticalMax = Blocker.Base.Z + Blocker.Height - Mover.Base.Z;
	const bool bInitiallyOverlapInHeight = VerticalMin < 0.0 && VerticalMax > 0.0;
	// Contact is reconstructed in world space, so a tangent can inherit rounding both
	// from that position and from cancellation in the dot product against the body.
	double ApproachTolerance = 0.0;
	if (bUseTangentRoundoffTolerance && Approach < 0.0)
	{
		const double WorldScaleX = FMath::Max(FMath::Abs(Mover.Base.X), FMath::Abs(Blocker.Base.X));
		const double WorldScaleY = FMath::Max(FMath::Abs(Mover.Base.Y), FMath::Abs(Blocker.Base.Y));
		const double PositionRoundoff = WorldScaleX * FMath::Abs(Delta.X) + WorldScaleY * FMath::Abs(Delta.Y);
		ApproachTolerance = (2.0 * PositionRoundoff + 8.0 * (FMath::Abs(ApproachX) + FMath::Abs(ApproachY))) * DBL_EPSILON;
	}
	if (Approach >= -ApproachTolerance && (ClearanceSquared >= 0.0 || bInitiallyOverlapInHeight))
	{
		return false;
	}

	const double Discriminant = FMath::Square(Approach) - TravelSquared * ClearanceSquared;
	if (Discriminant <= 0.0)
	{
		return false;
	}

	const double Root = FMath::Sqrt(Discriminant);
	double Enter = ClearanceSquared <= 0.0 ? 0.0 : ClearanceSquared / (-Approach + Root);
	double Exit = FMath::Min(InOutTime, (-Approach + Root) / TravelSquared);
	if (FMath::IsNearlyZero(Delta.Z))
	{
		if (!bInitiallyOverlapInHeight)
		{
			return false;
		}
	}
	else
	{
		const double VerticalA = VerticalMin / Delta.Z;
		const double VerticalB = VerticalMax / Delta.Z;
		Enter = FMath::Max(Enter, FMath::Min(VerticalA, VerticalB));
		Exit = FMath::Min(Exit, FMath::Max(VerticalA, VerticalB));
	}

	if (Enter >= Exit)
	{
		return false;
	}

	InOutTime = Enter;
	OutNormal = (Offset + Delta * Enter).GetSafeNormal2D();
	if (OutNormal.IsNearlyZero())
	{
		OutNormal = -Delta.GetSafeNormal2D();
	}
	return true;
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASMassMonsterBodyContactTangentTest,
	"AS.Mass.Monster.BodyCollision.ContactTangent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASMassMonsterBodyContactTangentTest::RunTest(const FString& Parameters)
{
	using namespace ASMassMonsterBodyCollision;

	const FBody Blocker{FVector(15108.133, 81.992, 6010.0), 40.0f, 180.0f};
	FBody Mover{FVector(15028.901, 94.939, 6010.0), 40.0f, 180.0f};
	const FVector Delta = FVector(55.854, -593.129, 0.0) / 60.0;
	double ContactTime = 1.0;
	FVector Normal;
	if (!TestTrue(TEXT("The recorded body pair still has a first contact"), FindContact(Mover, Delta, Blocker, ContactTime, Normal)))
	{
		return false;
	}
	TestTrue(TEXT("First contact occurs partway through the move"), FMath::IsNearlyEqual(ContactTime, 0.1156231362, 1.0e-6));
	Mover.Base += ContactTime * Delta;
	const FVector Tangent = FVector::VectorPlaneProject((1.0 - ContactTime) * Delta, Normal);
	double SlideTime = 1.0;
	TestFalse(TEXT("The projected tangent does not re-hit the same body"), FindContact(Mover, Tangent, Blocker, SlideTime, Normal));

	const FBody OriginBody{FVector::ZeroVector, 40.0f, 80.0f};
	const FBody TouchingBody{FVector(-48.0, 64.0, 0.0), 40.0f, 80.0f};
	const FVector RoundedTangent(4.0, std::nextafter(3.0, 0.0), 0.0);
	SlideTime = 1.0;
	TestTrue(TEXT("Without the roundoff tolerance the same tangent falsely reports contact"),
		FindContact(TouchingBody, RoundedTangent, OriginBody, SlideTime, Normal, false));
	TestEqual(TEXT("The false contact clips the tangent immediately"), SlideTime, 0.0);
	SlideTime = 1.0;
	TestFalse(TEXT("One ULP of dot-product cancellation does not block tangential motion"),
		FindContact(TouchingBody, RoundedTangent, OriginBody, SlideTime, Normal));
	TestEqual(TEXT("An accepted tangent keeps the entire movement range"), SlideTime, 1.0);
	TestTrue(TEXT("A true inward step at contact is still clipped"),
		FindContact(TouchingBody, FVector(4.0, 3.0 - 1.0e-6, 0.0), OriginBody, SlideTime, Normal));
	TestEqual(TEXT("An inward step at contact is clipped immediately"), SlideTime, 0.0);

	const FBody DescendingBody{FVector(75.0, 0.0, 150.0), 40.0f, 80.0f};
	ContactTime = 1.0;
	TestTrue(TEXT("A descending body still collides when its height starts overlapping"),
		FindContact(DescendingBody, FVector(0.0, 20.0, -100.0), OriginBody, ContactTime, Normal));
	TestTrue(TEXT("The vertical contact time is preserved"), FMath::IsNearlyEqual(ContactTime, 0.7));
	return true;
}

#endif
