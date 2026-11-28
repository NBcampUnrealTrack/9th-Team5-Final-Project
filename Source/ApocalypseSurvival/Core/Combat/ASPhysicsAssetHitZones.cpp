#include "Core/Combat/ASPhysicsAssetHitZones.h"

#include "Components/SkeletalMeshComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/EngineTypes.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

namespace
{
	struct FProjectedCapsule
	{
		FVector Start;
		FVector End;
		double Radius;
	};

	FVector ProjectToCombatPlane(const FVector& Point)
	{
		return FVector(Point.X, Point.Y, 0.0);
	}

	bool ClipSegmentAxis(double Start, double Delta, double HalfExtent, double& EnterTime, double& ExitTime)
	{
		if (Delta == 0.0)
		{
			return FMath::Abs(Start) <= HalfExtent;
		}

		const double FirstTime = (-HalfExtent - Start) / Delta;
		const double SecondTime = (HalfExtent - Start) / Delta;
		EnterTime = FMath::Max(EnterTime, FMath::Min(FirstTime, SecondTime));
		ExitTime = FMath::Min(ExitTime, FMath::Max(FirstTime, SecondTime));
		return EnterTime <= ExitTime;
	}

	bool ClipSegmentToBox(const FVector& Start, const FVector& End, const FVector& Center,
		const FVector& Forward, const FVector& Right, const FVector& HalfExtent, double& EnterTime, double& ExitTime)
	{
		const FVector Offset = Start - Center;
		const FVector Delta = End - Start;
		EnterTime = 0.0;
		ExitTime = 1.0;
		return ClipSegmentAxis(Offset | Forward, Delta | Forward, HalfExtent.X, EnterTime, ExitTime)
			&& ClipSegmentAxis(Offset | Right, Delta | Right, HalfExtent.Y, EnterTime, ExitTime);
	}

	double FindCircleEntryTime(const FVector& Start, const FVector& Delta, const FVector& Center, double Radius)
	{
		const FVector Offset = Start - Center;
		const double RadiusSquared = FMath::Square(Radius);
		if (Offset.SizeSquared() <= RadiusSquared)
		{
			return 0.0;
		}

		const double DeltaSquared = Delta.SizeSquared();
		const double TowardCenter = -(Offset | Delta);
		if (TowardCenter <= 0.0 || DeltaSquared == 0.0)
		{
			return TNumericLimits<double>::Max();
		}

		const double PerpendicularSquared = FMath::Square(Offset.X * Delta.Y - Offset.Y * Delta.X) / DeltaSquared;
		if (PerpendicularSquared > RadiusSquared)
		{
			return TNumericLimits<double>::Max();
		}

		return FMath::Max(0.0, TowardCenter / DeltaSquared - FMath::Sqrt((RadiusSquared - PerpendicularSquared) / DeltaSquared));
	}

	double FindCapsuleEntryTime(const FProjectedCapsule& Capsule, const FVector& Start, const FVector& End, double SweepRadius)
	{
		// Sweeping a disk against the capsule expands the end circles and the intervening strip.
		const double Radius = Capsule.Radius + SweepRadius;
		const FVector AttackDelta = End - Start;
		double EnterTime = FindCircleEntryTime(Start, AttackDelta, Capsule.Start, Radius);
		const FVector Spine = Capsule.End - Capsule.Start;
		const double SpineLength = Spine.Size();
		if (SpineLength == 0.0)
		{
			return EnterTime;
		}

		EnterTime = FMath::Min(EnterTime, FindCircleEntryTime(Start, AttackDelta, Capsule.End, Radius));
		const FVector Forward = Spine / SpineLength;
		const FVector Right(-Forward.Y, Forward.X, 0.0);
		const double HalfLength = SpineLength * 0.5;
		double StripEnterTime = 0.0;
		double StripExitTime = 1.0;
		if (ClipSegmentToBox(Start, End, Capsule.Start + Spine * 0.5, Forward, Right,
			FVector(HalfLength, Radius, 0.0), StripEnterTime, StripExitTime))
		{
			EnterTime = FMath::Min(EnterTime, StripEnterTime);
		}
		return EnterTime;
	}

	bool FindEdgeHit(const FProjectedCapsule& Capsule, const FVector& EdgeStart, const FVector& EdgeEnd, FVector& OutContact)
	{
		FVector OnSpine;
		FVector OnEdge;
		FMath::SegmentDistToSegmentSafe(Capsule.Start, Capsule.End, EdgeStart, EdgeEnd, OnSpine, OnEdge);
		if (FVector::DistSquared(OnSpine, OnEdge) > FMath::Square(Capsule.Radius))
		{
			return false;
		}

		OutContact = OnEdge;
		return true;
	}

	bool FindRadiusOrConeHit(const FProjectedCapsule& Capsule, const FASCombatTargetQuery& Query, FVector& OutContact)
	{
		const FVector Origin = ProjectToCombatPlane(Query.SearchOrigin);
		const FVector ClosestSpinePoint = FMath::ClosestPointOnSegment(Origin, Capsule.Start, Capsule.End);
		const double Radius = Query.SearchRadius;
		const FVector Forward = Query.Direction.GetSafeNormal2D();
		const bool bUseAngle = Query.Shape == EASCombatTargetShape::Cone && Query.AngleDegrees < 360.0f && !Forward.IsZero();
		const double HalfAngle = FMath::Clamp<double>(Query.AngleDegrees, 1.0, 360.0) * 0.5;
		const double CosHalfAngle = bUseAngle ? FMath::Cos(FMath::DegreesToRadians(HalfAngle)) : 0.0;

		const auto TryRadialHit = [&](const FVector& SpinePoint)
		{
			const FVector Offset = SpinePoint - Origin;
			const double Distance = Offset.Size();
			if (Distance > Radius + Capsule.Radius || (bUseAngle && (Offset | Forward) < Distance * CosHalfAngle))
			{
				return false;
			}

			OutContact = SpinePoint - Offset.GetClampedToMaxSize(Capsule.Radius);
			return true;
		};

		if (TryRadialHit(ClosestSpinePoint))
		{
			return true;
		}
		if (!bUseAngle)
		{
			return false;
		}

		// Within the angle, minimum distance to the sector occurs at a spine endpoint, its projection
		// toward the origin, or where it crosses a radial edge. Outside the angle, the edges are nearest.
		return TryRadialHit(Capsule.Start) || TryRadialHit(Capsule.End)
			|| FindEdgeHit(Capsule, Origin, Origin + Forward.RotateAngleAxis(HalfAngle, FVector::UpVector) * Radius, OutContact)
			|| FindEdgeHit(Capsule, Origin, Origin + Forward.RotateAngleAxis(-HalfAngle, FVector::UpVector) * Radius, OutContact);
	}

	bool FindBoxHit(const FProjectedCapsule& Capsule, const FASCombatTargetQuery& Query, FVector& OutContact)
	{
		const FVector Forward = Query.Direction.GetSafeNormal2D();
		if (Forward.IsZero())
		{
			return false;
		}

		const FVector Center = ProjectToCombatPlane(Query.SearchOrigin);
		const FVector Right(-Forward.Y, Forward.X, 0.0);
		const FVector HalfExtent(FMath::Max(0.0, Query.BoxHalfExtent.X), FMath::Max(0.0, Query.BoxHalfExtent.Y), 0.0);
		double EnterTime = 0.0;
		double ExitTime = 1.0;
		if (ClipSegmentToBox(Capsule.Start, Capsule.End, Center, Forward, Right, HalfExtent, EnterTime, ExitTime))
		{
			OutContact = FMath::ClosestPointOnSegment(Center,
				FMath::Lerp(Capsule.Start, Capsule.End, EnterTime), FMath::Lerp(Capsule.Start, Capsule.End, ExitTime));
			return true;
		}

		const FVector ForwardOffset = Forward * HalfExtent.X;
		const FVector RightOffset = Right * HalfExtent.Y;
		const FVector Corners[] =
		{
			Center + ForwardOffset + RightOffset,
			Center + ForwardOffset - RightOffset,
			Center - ForwardOffset - RightOffset,
			Center - ForwardOffset + RightOffset,
		};
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Corners); ++Index)
		{
			if (FindEdgeHit(Capsule, Corners[Index], Corners[(Index + 1) % UE_ARRAY_COUNT(Corners)], OutContact))
			{
				return true;
			}
		}
		return false;
	}
}

bool ASPhysicsAssetHitZones::FindHit(const USkeletalMeshComponent& Mesh, const FASCombatTargetQuery& Query,
	double MinZ, double MaxZ, FVector& OutHitLocation)
{
	const UPhysicsAsset* PhysicsAsset = Mesh.GetPhysicsAsset();
	if (!PhysicsAsset || !Mesh.IsRegistered() || Query.SearchRadius < 0.0f || MinZ > MaxZ)
	{
		return false;
	}

	const FVector SortOrigin = Query.SortPolicy == EASCombatTargetSortPolicy::NearestToPriorityLocation
		? Query.PriorityLocation : Query.SearchOrigin;
	double BestSortKey = TNumericLimits<double>::Max();
	const auto TestCapsule = [&](const FVector& Start, const FVector& End, double Radius)
	{
		const double SafeRadius = FMath::Max(0.0, Radius);
		if (FMath::Max(Start.Z, End.Z) + SafeRadius < MinZ || FMath::Min(Start.Z, End.Z) - SafeRadius > MaxZ)
		{
			return;
		}

		const FProjectedCapsule Capsule{ ProjectToCombatPlane(Start), ProjectToCombatPlane(End), SafeRadius };
		if (Query.Shape == EASCombatTargetShape::Segment)
		{
			const double Time = FindCapsuleEntryTime(Capsule, ProjectToCombatPlane(Query.SearchOrigin),
				ProjectToCombatPlane(Query.EndLocation), Query.SearchRadius);
			if (Time <= 1.0 && Time < BestSortKey)
			{
				BestSortKey = Time;
				OutHitLocation = FMath::Lerp(Query.SearchOrigin, Query.EndLocation, Time);
			}
			return;
		}

		FVector Contact;
		const bool bHit = Query.Shape == EASCombatTargetShape::Box
			? FindBoxHit(Capsule, Query, Contact)
			: FindRadiusOrConeHit(Capsule, Query, Contact);
		if (bHit)
		{
			const double SortKey = FVector::DistSquared2D(SortOrigin, Contact);
			if (SortKey < BestSortKey)
			{
				BestSortKey = SortKey;
				const FVector Spine = Capsule.End - Capsule.Start;
				const double SpineLengthSquared = Spine.SizeSquared();
				const double SpineTime = SpineLengthSquared > 0.0
					? FMath::Clamp(((Contact - Capsule.Start) | Spine) / SpineLengthSquared, 0.0, 1.0) : 0.0;
				OutHitLocation = FVector(Contact.X, Contact.Y, FMath::Lerp(Start.Z, End.Z, SpineTime));
			}
		}
	};

	for (const USkeletalBodySetup* BodySetup : PhysicsAsset->SkeletalBodySetups)
	{
		const int32 BoneIndex = BodySetup ? Mesh.GetBoneIndex(BodySetup->BoneName) : INDEX_NONE;
		if (BoneIndex == INDEX_NONE)
		{
			continue;
		}

		const FTransform BoneToWorld = Mesh.GetBoneTransform(BoneIndex);
		const FVector Scale = BoneToWorld.GetScale3D();
		for (const FKSphereElem& Sphere : BodySetup->AggGeom.SphereElems)
		{
			if (!CollisionEnabledHasQuery(Sphere.GetCollisionEnabled()))
			{
				continue;
			}

			const FKSphereElem ScaledSphere = Sphere.GetFinalScaled(Scale, FTransform::Identity);
			const FVector Center = BoneToWorld.TransformPositionNoScale(ScaledSphere.Center);
			TestCapsule(Center, Center, ScaledSphere.Radius);
		}
		for (const FKSphylElem& Sphyl : BodySetup->AggGeom.SphylElems)
		{
			if (!CollisionEnabledHasQuery(Sphyl.GetCollisionEnabled()))
			{
				continue;
			}

			const FKSphylElem ScaledSphyl = Sphyl.GetFinalScaled(Scale, FTransform::Identity);
			const FVector Center = BoneToWorld.TransformPositionNoScale(ScaledSphyl.Center);
			const FVector HalfSpine = BoneToWorld.TransformVectorNoScale(ScaledSphyl.Rotation.RotateVector(FVector::UpVector))
				* (ScaledSphyl.Length * 0.5);
			TestCapsule(Center - HalfSpine, Center + HalfSpine, ScaledSphyl.Radius);
		}
	}
	return BestSortKey < TNumericLimits<double>::Max();
}
