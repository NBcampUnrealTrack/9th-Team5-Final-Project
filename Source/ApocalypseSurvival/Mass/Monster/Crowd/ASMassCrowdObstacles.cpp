#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"

namespace
{
	FVector MakeFallbackNormal(const uint32 EntityHash, const uint32 ObstacleHash)
	{
		const uint32 Hash = HashCombineFast(EntityHash, ObstacleHash);
		const float Angle = static_cast<float>(Hash % 3600u) * (UE_TWO_PI / 3600.0f);
		return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
	}

	float MakeFallbackSign(const uint32 EntityHash, const uint32 ObstacleHash, const uint32 AxisSalt)
	{
		return (HashCombineFast(HashCombineFast(EntityHash, ObstacleHash), AxisSalt) & 1u) != 0u
			? 1.0f : -1.0f;
	}

	FVector2D ToLocal(const FASCrowdObstacle& Obstacle, const FVector2D& Point)
	{
		return FVector2D(Obstacle.Rotation.UnrotateVector(FVector(Point - Obstacle.Center, 0.0)));
	}

	bool ClipAxis(const double Start, const double Delta, const double HalfExtent, double& Enter, double& Exit)
	{
		if (FMath::Abs(Delta) <= UE_DOUBLE_SMALL_NUMBER)
		{
			return FMath::Abs(Start) <= HalfExtent;
		}
		const double Low = (-HalfExtent - Start) / Delta;
		const double High = (HalfExtent - Start) / Delta;
		Enter = FMath::Max(Enter, FMath::Min(Low, High));
		Exit = FMath::Min(Exit, FMath::Max(Low, High));
		return Enter <= Exit;
	}
}

FVector ASMassCrowdObstacles::CalculateCorrection(const FASCrowdObstacle& Obstacle, const uint32 EntityHash,
	const FVector& AgentLocation, const float AgentRadius, const float Padding)
{
	const float Clearance = AgentRadius + Padding;
	if (!Obstacle.bIsBox)
	{
		const FVector Delta(FVector2D(AgentLocation) - Obstacle.Center, 0.0);
		const float MinimumDistance = Clearance + Obstacle.Radius;
		const float DistanceSquared = Delta.SizeSquared2D();
		if (DistanceSquared >= FMath::Square(MinimumDistance))
		{
			return FVector::ZeroVector;
		}

		const float Distance = FMath::Sqrt(DistanceSquared);
		const FVector Normal = Distance > KINDA_SMALL_NUMBER
			? Delta / Distance
			: MakeFallbackNormal(EntityHash, Obstacle.StableHash);
		return Normal * (MinimumDistance - Distance);
	}

	const FVector2D LocalLocation = ToLocal(Obstacle, FVector2D(AgentLocation));
	const FVector2D ClosestPoint(
		FMath::Clamp(LocalLocation.X, -Obstacle.BoxHalfExtent.X, Obstacle.BoxHalfExtent.X),
		FMath::Clamp(LocalLocation.Y, -Obstacle.BoxHalfExtent.Y, Obstacle.BoxHalfExtent.Y));
	const FVector2D LocalDelta = LocalLocation - ClosestPoint;
	const float DistanceSquared = LocalDelta.SizeSquared();

	FVector LocalCorrection = FVector::ZeroVector;
	if (DistanceSquared > KINDA_SMALL_NUMBER)
	{
		if (DistanceSquared >= FMath::Square(Clearance))
		{
			return FVector::ZeroVector;
		}

		const float Distance = FMath::Sqrt(DistanceSquared);
		const FVector2D Correction2D = LocalDelta / Distance * (Clearance - Distance);
		LocalCorrection.X = Correction2D.X;
		LocalCorrection.Y = Correction2D.Y;
	}
	else
	{
		// The agent center is inside the box footprint. Push it through the nearest expanded face.
		const float PenetrationX = Obstacle.BoxHalfExtent.X + Clearance - FMath::Abs(LocalLocation.X);
		const float PenetrationY = Obstacle.BoxHalfExtent.Y + Clearance - FMath::Abs(LocalLocation.Y);
		if (PenetrationX <= PenetrationY)
		{
			const float Sign = FMath::Abs(LocalLocation.X) > KINDA_SMALL_NUMBER
				? FMath::Sign(LocalLocation.X)
				: MakeFallbackSign(EntityHash, Obstacle.StableHash, 0x58u);
			LocalCorrection.X = Sign * PenetrationX;
		}
		else
		{
			const float Sign = FMath::Abs(LocalLocation.Y) > KINDA_SMALL_NUMBER
				? FMath::Sign(LocalLocation.Y)
				: MakeFallbackSign(EntityHash, Obstacle.StableHash, 0x59u);
			LocalCorrection.Y = Sign * PenetrationY;
		}
	}

	return Obstacle.Rotation.RotateVector(LocalCorrection);
}

double ASMassCrowdObstacles::DistanceSquaredToShape(const FASCrowdObstacle& Obstacle,
	const FVector2D& Point, const double Expansion)
{
	if (!Obstacle.bIsBox)
	{
		return FMath::Square(FMath::Max(0.0, FVector2D::Distance(Point, Obstacle.Center) - Obstacle.Radius - Expansion));
	}
	const FVector2D Local = ToLocal(Obstacle, Point);
	const double OutsideX = FMath::Max(0.0, FMath::Abs(Local.X) - Obstacle.BoxHalfExtent.X - Expansion);
	const double OutsideY = FMath::Max(0.0, FMath::Abs(Local.Y) - Obstacle.BoxHalfExtent.Y - Expansion);
	return FMath::Square(OutsideX) + FMath::Square(OutsideY);
}

bool ASMassCrowdObstacles::Contains(const FASCrowdObstacle& Obstacle, const FVector2D& Point, const double Expansion)
{
	return DistanceSquaredToShape(Obstacle, Point, Expansion) == 0.0;
}

FBox2D ASMassCrowdObstacles::GetBounds(const FASCrowdObstacle& Obstacle, const double Expansion)
{
	FVector2D Extent(Obstacle.Radius + Expansion, Obstacle.Radius + Expansion);
	if (Obstacle.bIsBox)
	{
		const FVector2D AxisX(Obstacle.Rotation.GetAxisX());
		const FVector2D AxisY(Obstacle.Rotation.GetAxisY());
		const double ExtentX = Obstacle.BoxHalfExtent.X + Expansion;
		const double ExtentY = Obstacle.BoxHalfExtent.Y + Expansion;
		Extent.X = FMath::Abs(AxisX.X) * ExtentX + FMath::Abs(AxisY.X) * ExtentY;
		Extent.Y = FMath::Abs(AxisX.Y) * ExtentX + FMath::Abs(AxisY.Y) * ExtentY;
	}
	return FBox2D(Obstacle.Center - Extent, Obstacle.Center + Extent);
}

bool ASMassCrowdObstacles::ClipSegment(const FASCrowdObstacle& Obstacle, const FVector2D Start, const FVector2D End,
	const double Expansion, double& OutEnter, double& OutExit)
{
	OutEnter = 0.0;
	OutExit = 1.0;
	if (Obstacle.bIsBox)
	{
		const FVector2D LocalStart = ToLocal(Obstacle, Start);
		const FVector2D LocalDelta = ToLocal(Obstacle, End) - LocalStart;
		return ClipAxis(LocalStart.X, LocalDelta.X, Obstacle.BoxHalfExtent.X + Expansion, OutEnter, OutExit)
			&& ClipAxis(LocalStart.Y, LocalDelta.Y, Obstacle.BoxHalfExtent.Y + Expansion, OutEnter, OutExit);
	}

	const FVector2D Offset = Start - Obstacle.Center;
	const FVector2D Delta = End - Start;
	const double A = Delta.SizeSquared();
	const double B = FVector2D::DotProduct(Offset, Delta);
	const double C = Offset.SizeSquared() - FMath::Square(Obstacle.Radius + Expansion);
	if (A <= UE_DOUBLE_SMALL_NUMBER)
	{
		return C <= 0.0;
	}
	const double Discriminant = B * B - A * C;
	if (Discriminant < 0.0)
	{
		return false;
	}
	const double Root = FMath::Sqrt(Discriminant);
	OutEnter = FMath::Max(0.0, (-B - Root) / A);
	OutExit = FMath::Min(1.0, (-B + Root) / A);
	return OutEnter <= OutExit;
}
