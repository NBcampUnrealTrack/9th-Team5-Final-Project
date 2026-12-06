#include "Characters/Enemy/BossSpider/ASBossSpiderPoisonBeamTrace.h"

#include "Characters/Enemy/Data/ASBossSpiderPatternSet.h"
#include "CollisionShape.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

FASPoisonBeamTraceParams::FASPoisonBeamTraceParams()
{
	static const FASBossSpiderPoisonOrbConfig Defaults;
	MaxLength = Defaults.BeamMaxLength;
	Width = Defaults.BeamWidth;
	CellSize = Defaults.CorrosionCellSize;
	ExitProbeLength = Defaults.ExitProbeLength;
	WalkableFloorZ = GetDefault<UCharacterMovementComponent>()->GetWalkableFloorZ();
	MaxPierces = Defaults.MaxPiercesPerBeam;
	ObjectTypes = FCollisionObjectQueryParams(Defaults.BlockingObjectTypes);
}

FIntPoint FASBossSpiderPoisonBeamTrace::CellOf(const FVector& Position, const float CellSize)
{
	return FIntPoint(FMath::FloorToInt32(Position.X / CellSize), FMath::FloorToInt32(Position.Y / CellSize));
}

float FASBossSpiderPoisonBeamTrace::FiringRange(const float MaxLength, const double FireElapsedTime, const float ExtendTime)
{
	return ExtendTime > 0.0f
		? MaxLength * static_cast<float>(FMath::Clamp(FireElapsedTime / ExtendTime, 0.0, 1.0)) : MaxLength;
}

void FASBossSpiderPoisonBeamTrace::TraceBeam(const FASPoisonBeamTraceParams& In, FASPoisonBeamTraceResult& Out)
{
	Out = {};
	Out.Length = In.MaxLength;
	if (!In.World)
	{
		return;
	}

	float Traveled = 0.0f;
	FVector SegmentStart = In.Start;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(BossSpiderPoisonBeam), false, In.IgnoreActor);
	const FCollisionShape BeamSlice = FCollisionShape::MakeBox(FVector(1.0, In.Width * 0.5, 1.0));
	const FQuat SweepRotation = In.Direction.ToOrientationQuat();
	TArray<FHitResult> Hits;

	for (int32 Iteration = 0; Iteration <= In.MaxPierces; ++Iteration)
	{
		const float Remaining = In.MaxLength - Traveled;
		if (Remaining <= 1.0f)
		{
			return;
		}

		Hits.Reset();
		In.World->SweepMultiByObjectType(Hits, SegmentStart, SegmentStart + In.Direction * Remaining,
			SweepRotation, In.ObjectTypes, BeamSlice, QueryParams);
		Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
		const FHitResult* BlockHit = Hits.FindByPredicate([&In](const FHitResult& Hit)
		{
			return Hit.ImpactNormal.Z < In.WalkableFloorZ;
		});
		if (!BlockHit)
		{
			return;
		}

		const FVector HitPoint = BlockHit->bStartPenetrating ? SegmentStart : FVector(BlockHit->ImpactPoint);
		const FVector HitNormal = BlockHit->bStartPenetrating ? -In.Direction : FVector(BlockHit->ImpactNormal);
		const FASPoisonBeamSurface EntrySurface = BlockHit->bStartPenetrating
			? FASPoisonBeamSurface{} : FASPoisonBeamSurface{BlockHit->GetComponent(), BlockHit->Item};
		const FIntPoint Cell = CellOf(HitPoint, In.CellSize);
		if (In.PiercedCells && In.PiercedCells->Contains(Cell) && Iteration < In.MaxPierces)
		{
			UPrimitiveComponent* BlockComponent = BlockHit->GetComponent();
			const FVector ExitTraceStart = HitPoint + In.Direction * In.ExitProbeLength;
			FHitResult ExitHit;
			const bool bFoundExit = BlockComponent && BlockComponent->LineTraceComponent(
				ExitHit, ExitTraceStart, HitPoint - In.Direction, QueryParams);
			const FVector ExitPoint = bFoundExit ? FVector(ExitHit.ImpactPoint) : ExitTraceStart;
			const FVector ExitNormal = bFoundExit ? FVector(ExitHit.ImpactNormal) : In.Direction;
			// A probe fallback can still advance gameplay tracing. It has no surface to receive FX.
			const FASPoisonBeamSurface ExitHitSurface{ExitHit.GetComponent(), ExitHit.Item};
			const bool bVerifiedExit = bFoundExit && !ExitHit.bStartPenetrating && EntrySurface.IsValid()
				&& ExitHitSurface == EntrySurface && FVector::DotProduct(ExitNormal, In.Direction) > 0.0
				&& FVector::DotProduct(ExitPoint - HitPoint, In.Direction) > 0.0;
			Out.Pierces.Add({Cell, HitPoint, HitNormal, ExitPoint, ExitNormal, EntrySurface,
				bVerifiedExit ? ExitHitSurface : FASPoisonBeamSurface{}});
			if (BlockComponent)
			{
				QueryParams.AddIgnoredComponent(BlockComponent);
			}
			Traveled = static_cast<float>(FVector::DotProduct(ExitPoint - In.Start, In.Direction)) + 2.0f;
			SegmentStart = In.Start + In.Direction * Traveled;
			continue;
		}

		Out.Length = BlockHit->bStartPenetrating ? Traveled : Traveled + BlockHit->Distance;
		Out.bBlocked = true;
		Out.ImpactPoint = HitPoint;
		Out.ImpactNormal = HitNormal;
		Out.ImpactCell = Cell;
		Out.ImpactSurface = EntrySurface;
		return;
	}
}

bool FASBossSpiderPoisonBeamTrace::RegisterCorrosionTouch(FASPoisonCellCorrosion& Cell, const int32 BeamIndex,
	const double Now, const float RearmTime, const int32 PiercePassCount)
{
	const double* LastTouch = Cell.LastTouchByBeam.Find(BeamIndex);
	const bool bNewPass = !LastTouch || Now - *LastTouch > RearmTime;
	Cell.LastTouchByBeam.Add(BeamIndex, Now);
	if (!bNewPass)
	{
		return false;
	}
	++Cell.Passes;
	return Cell.Passes == FMath::Max(1, PiercePassCount);
}

float FASBossSpiderPoisonBeamTrace::InitialAngleDegrees(const FVector& Center, const FVector& Target, const int32 OrbCount)
{
	const FVector Delta = Target - Center;
	const double TargetYaw = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
	const float Spacing = 360.0f / OrbCount;
	return static_cast<float>(TargetYaw) + Spacing * 0.5f;
}

float FASBossSpiderPoisonBeamTrace::FireAngularVelocityDegrees(const float FireElapsedTime, const float SpinSign,
	const float WindupYawRate, const float FireYawRate, const float YawRampTime,
	const float ReverseAtFireTime, const float ReverseBlendTime)
{
	const float RampAlpha = YawRampTime > 0.0f ? FMath::Clamp(FireElapsedTime / YawRampTime, 0.0f, 1.0f) : 1.0f;
	const float Speed = FMath::Lerp(WindupYawRate, FireYawRate, RampAlpha);
	const float ReverseFactor = ReverseAtFireTime > 0.0f && FireElapsedTime >= ReverseAtFireTime
		? FMath::Lerp(1.0f, -1.0f, FMath::Clamp((FireElapsedTime - ReverseAtFireTime) / ReverseBlendTime, 0.0f, 1.0f))
		: 1.0f;
	return SpinSign * Speed * ReverseFactor;
}

FASPoisonOrbBeamGeometry FASBossSpiderPoisonBeamTrace::OrbGeometry(const FVector& Center, const float BeamZ,
	const float CapsuleRadius, const float OrbitRadius, const float PinwheelAngleDegrees,
	const int32 OrbCount, const float AngleDegrees, const int32 OrbIndex)
{
	const double OrbYaw = AngleDegrees + OrbIndex * (360.0 / OrbCount);
	const double OrbRadians = FMath::DegreesToRadians(OrbYaw);
	const double BeamRadians = FMath::DegreesToRadians(OrbYaw + PinwheelAngleDegrees);
	const FVector CenterAtBeamHeight(Center.X, Center.Y, BeamZ);
	const FVector RadialDirection(FMath::Cos(OrbRadians), FMath::Sin(OrbRadians), 0.0);
	return {
		CenterAtBeamHeight + RadialDirection * OrbitRadius,
		FVector(FMath::Cos(BeamRadians), FMath::Sin(BeamRadians), 0.0),
		CenterAtBeamHeight + RadialDirection * CapsuleRadius,
		RadialDirection
	};
}
