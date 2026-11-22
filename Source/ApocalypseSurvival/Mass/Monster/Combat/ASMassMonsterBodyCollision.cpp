#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"

bool ASMassMonsterBodyCollision::FindContact(const FBody& Mover, const FVector& Delta, const FBody& Blocker,
	double& InOutTime, FVector& OutNormal)
{
	const FVector Offset(Mover.Base.X - Blocker.Base.X, Mover.Base.Y - Blocker.Base.Y, 0.0);
	const double Approach = Offset.X * Delta.X + Offset.Y * Delta.Y;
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
	if (Approach >= 0.0 && (ClearanceSquared >= 0.0 || bInitiallyOverlapInHeight))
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
