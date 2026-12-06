#include "Characters/Enemy/ZombieElite/ASZombieEliteCharacter.h"

#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TwoBoneIK.h"

namespace
{
	double GetPlantHeight(const FVector& Position, const FVector& FloorPoint, const FVector& FloorNormal,
		const double SoleOffset, const FTransform& MeshToWorld)
	{
		const double FloorZ = FloorPoint.Z
			- (FloorNormal.X * (Position.X - FloorPoint.X) + FloorNormal.Y * (Position.Y - FloorPoint.Y))
			/ FMath::Max(FloorNormal.Z, UE_KINDA_SMALL_NUMBER);
		return FloorZ + MeshToWorld.TransformVector(FVector::UpVector * SoleOffset).Size();
	}
}

void UASZombieEliteAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	TurnLegMesh.Reset();
	bTurnLegsValid = false;
	bHasPreviousPose = false;
	TurnPelvisDrop = 0.0;
	ResetTurnSteps();
	ResetWalkPlants();
}

void UASZombieEliteAnimInstance::NativeUpdateAnimation(const float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const APawn* Pawn = TryGetPawnOwner();
	GroundSpeed = Pawn ? Pawn->GetVelocity().Size2D() : 0.0f;
	if (const AASZombieEliteCharacter* Zombie = Cast<AASZombieEliteCharacter>(Pawn))
	{
		GroundSpeed *= Zombie->GetLocomotionPlaybackScale();
	}
}

void UASZombieEliteAnimInstance::NativePostEvaluateAnimation()
{
	Super::NativePostEvaluateAnimation();
	USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	AASZombieEliteCharacter* Zombie = Cast<AASZombieEliteCharacter>(TryGetPawnOwner());
	if (Mesh && Zombie)
	{
		UpdateLocomotionPose(*Mesh, *Zombie);
		Zombie->ApplyPostEvaluatePose(*Mesh);
	}
}

float UASZombieEliteAnimInstance::GetWalkPlantWeight(const bool bLeftFoot) const
{
	return WalkFeet[bLeftFoot ? 0 : 1].Weight;
}

void UASZombieEliteAnimInstance::CacheTurnLegs(USkeletalMeshComponent& Mesh, const FASZombieEliteLocomotionConfig& Config)
{
	USkeletalMesh* Asset = Mesh.GetSkeletalMeshAsset();
	TurnLegMesh = Asset;
	bTurnLegsValid = false;
	bHasPreviousPose = false;
	TurnPelvisBones.Reset();
	TurnPelvisDrop = 0.0;
	ResetTurnSteps();
	ResetWalkPlants();
	if (!Asset)
	{
		return;
	}

	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	const TArray<FTransform>& LocalReferencePose = Skeleton.GetRefBonePose();
	TArray<FTransform> ReferencePose;
	ReferencePose.Reserve(LocalReferencePose.Num());
	for (int32 Bone = 0; Bone < LocalReferencePose.Num(); ++Bone)
	{
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		const FTransform ComponentBone = Parent != INDEX_NONE
			? LocalReferencePose[Bone] * ReferencePose[Parent] : LocalReferencePose[Bone];
		ReferencePose.Add(ComponentBone);
	}
	const double ReferenceSoleZ = Asset->GetImportedBounds().GetBox().Min.Z;
	const FName FootNames[] = {Config.LeftFoot, Config.RightFoot};
	const FName PlantNames[] = {Config.LeftPlantBone, Config.RightPlantBone};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(TurnLegs); ++Index)
	{
		FTurnLeg& Leg = TurnLegs[Index];
		Leg = FTurnLeg();
		Leg.Foot = Skeleton.FindBoneIndex(FootNames[Index]);
		Leg.Plant = Skeleton.FindBoneIndex(PlantNames[Index]);
		if (Leg.Foot == INDEX_NONE)
		{
			return;
		}
		if (Leg.Plant == INDEX_NONE || Skeleton.GetParentIndex(Leg.Plant) != Leg.Foot)
		{
			Leg.Plant = Leg.Foot;
		}
		Leg.Calf = Skeleton.GetParentIndex(Leg.Foot);
		Leg.Thigh = Leg.Calf != INDEX_NONE ? Skeleton.GetParentIndex(Leg.Calf) : INDEX_NONE;
		if (Leg.Thigh == INDEX_NONE)
		{
			return;
		}
		Leg.SoleOffset = FMath::Max(0.0, ReferencePose[Leg.Plant].GetLocation().Z - ReferenceSoleZ);
		Leg.ReferencePlantRotation = ReferencePose[Leg.Plant].GetRotation();

		// Store the nearest solved ancestor so twists and toe bones keep their authored relative transforms.
		for (int32 Bone = Leg.Thigh + 1; Bone < Skeleton.GetNum(); ++Bone)
		{
			if (Bone == Leg.Calf || Bone == Leg.Foot)
			{
				continue;
			}
			int32 Parent = Skeleton.GetParentIndex(Bone);
			while (Parent > Leg.Thigh && Parent != Leg.Calf && Parent != Leg.Foot)
			{
				Parent = Skeleton.GetParentIndex(Parent);
			}
			if (Parent == Leg.Thigh || Parent == Leg.Calf || Parent == Leg.Foot)
			{
				Leg.Descendants.Emplace(Bone, Parent);
			}
		}
	}
	const int32 Pelvis = Skeleton.GetParentIndex(TurnLegs[0].Thigh);
	if (Pelvis != INDEX_NONE && Skeleton.GetParentIndex(TurnLegs[1].Thigh) == Pelvis)
	{
		TurnPelvisBones.Add(Pelvis);
		for (int32 Bone = Pelvis + 1; Bone < Skeleton.GetNum(); ++Bone)
		{
			int32 Parent = Skeleton.GetParentIndex(Bone);
			while (Parent > Pelvis)
			{
				Parent = Skeleton.GetParentIndex(Parent);
			}
			if (Parent == Pelvis)
			{
				TurnPelvisBones.Add(Bone);
			}
		}
	}
	bTurnLegsValid = true;
}

void UASZombieEliteAnimInstance::ResetTurnSteps()
{
	TurnPlantedFoot = NAME_None;
	TurnPlantedFootTargetZ = 0.0f;
	SwingLeg = INDEX_NONE;
	SwingProgress = 0.0f;
	MoveBlendWeight = 1.0f;
	SettledFeet = 0;
	bTurnPoseSettled = false;
}

void UASZombieEliteAnimInstance::UpdateLocomotionPose(USkeletalMeshComponent& Mesh, const AASZombieEliteCharacter& Zombie)
{
	const FASZombieEliteLocomotionConfig& Config = Zombie.LocomotionConfig;
	if (TurnLegMesh.Get() != Mesh.GetSkeletalMeshAsset())
	{
		CacheTurnLegs(Mesh, Config);
	}

	TArray<FTransform>& Pose = Mesh.GetEditableComponentSpaceTransforms();
	const UCharacterMovementComponent* Movement = Zombie.GetCharacterMovement();
	const FFindFloorResult& Floor = Movement->CurrentFloor;
	if (!bTurnLegsValid || !Pose.IsValidIndex(TurnLegs[0].Plant) || !Pose.IsValidIndex(TurnLegs[1].Plant)
		|| !Zombie.GetWorld() || !Movement->IsMovingOnGround() || !Floor.IsWalkableFloor()
		|| Zombie.IsLocomotionFacingLocked() || IsAnyMontagePlaying())
	{
		bHasPreviousPose = false;
		TurnPelvisDrop = 0.0;
		ResetTurnSteps();
		ResetWalkPlants();
		return;
	}

	const FTransform MeshToWorld = Mesh.GetComponentTransform();
	const FVector MeshLocation = MeshToWorld.GetLocation();
	const float Yaw = MeshToWorld.Rotator().Yaw;
	const double Now = Zombie.GetWorld()->GetTimeSeconds();
	const FTransform AnimatedFeet[] = {Pose[TurnLegs[0].Plant] * MeshToWorld, Pose[TurnLegs[1].Plant] * MeshToWorld};
	const float YawDelta = bHasPreviousPose ? FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw) : 0.0f;
	const float DeltaTime = bHasPreviousPose ? static_cast<float>(FMath::Max(0.0, Now - PreviousPoseTime)) : 0.0f;
	const double ResetDistance = Zombie.GetCapsuleComponent()->GetScaledCapsuleRadius();
	const bool bContinuousPose = bHasPreviousPose && FVector::DistSquared(MeshLocation, PreviousMeshLocation) < FMath::Square(ResetDistance);
	if (!bContinuousPose)
	{
		TurnPelvisDrop = 0.0;
		ResetTurnSteps();
	}

	const bool bStationary = Zombie.GetVelocity().Size2D() <= Config.TurnStepSpeedLimit;
	const bool bTurning = bContinuousPose && bStationary && !FMath::IsNearlyZero(YawDelta);
	if (bTurning)
	{
		if (SwingLeg == INDEX_NONE)
		{
			FootAnchors[0] = PreviousFeet[0];
			FootAnchors[1] = PreviousFeet[1];
			// Leave the lower foot planted when a turn starts partway through an ordinary stride.
			SwingLeg = FootAnchors[0].GetLocation().Z > FootAnchors[1].GetLocation().Z ? 0 : 1;
			SwingStart = FootAnchors[SwingLeg];
			const int32 Support = 1 - SwingLeg;
			GroundTurnFoot(FootAnchors[Support], TurnLegs[Support], MeshToWorld,
				Floor.HitResult.ImpactPoint, Floor.HitResult.ImpactNormal);
		}
		SettledFeet = 0;
		bTurnPoseSettled = false;
	}

	const float SettleTime = FMath::Max(Config.TurnStepSettleTime, UE_KINDA_SMALL_NUMBER);
	if (SwingLeg != INDEX_NONE && bStationary)
	{
		MoveBlendWeight = 1.0f;
		if (!bTurnPoseSettled)
		{
			const float StepAngle = FMath::Max(Config.TurnStepAngleDegrees, UE_KINDA_SMALL_NUMBER);
			const float StepDelta = bTurning ? FMath::Abs(YawDelta) / StepAngle : DeltaTime / SettleTime;
			SwingProgress = FMath::Min(1.0f, SwingProgress + StepDelta);
			FTransform Destination = AnimatedFeet[SwingLeg];
			GroundTurnFoot(Destination, TurnLegs[SwingLeg], MeshToWorld,
				Floor.HitResult.ImpactPoint, Floor.HitResult.ImpactNormal);
			FootAnchors[SwingLeg].Blend(SwingStart, Destination, FMath::SmoothStep(0.0f, 1.0f, SwingProgress));
			if (SwingProgress < 1.0f)
			{
				FootAnchors[SwingLeg].AddToTranslation(FVector::UpVector * (Config.TurnStepHeight * FMath::Sin(UE_PI * SwingProgress)));
			}
			else
			{
				// Transfer support only after the swing foot has reached the floor-relative landing pose.
				bTurnPoseSettled = !bTurning && ++SettledFeet >= UE_ARRAY_COUNT(TurnLegs);
				SwingLeg = 1 - SwingLeg;
				SwingStart = FootAnchors[SwingLeg];
				SwingProgress = 0.0f;
			}
		}
	}
	else if (SwingLeg != INDEX_NONE)
	{
		MoveBlendWeight = FMath::Max(0.0f, MoveBlendWeight - DeltaTime / FMath::Max(Config.TurnStepMoveBlendTime, UE_KINDA_SMALL_NUMBER));
		if (MoveBlendWeight <= 0.0f)
		{
			ResetTurnSteps();
		}
	}

	TurnPlantedFoot = NAME_None;
	TurnPlantedFootTargetZ = 0.0f;
	if (SwingLeg != INDEX_NONE || TurnPelvisDrop > UE_KINDA_SMALL_NUMBER)
	{
		if (SwingLeg != INDEX_NONE && bStationary && !bTurnPoseSettled)
		{
			const int32 Support = 1 - SwingLeg;
			TurnPlantedFoot = Mesh.GetBoneName(TurnLegs[Support].Plant);
			TurnPlantedFootTargetZ = FootAnchors[Support].GetLocation().Z;
		}
		FTransform Goals[2] = {AnimatedFeet[0], AnimatedFeet[1]};
		if (SwingLeg != INDEX_NONE)
		{
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(TurnLegs); ++Index)
			{
				Goals[Index].Blend(AnimatedFeet[Index], FootAnchors[Index], MoveBlendWeight);
			}
		}
		UpdateTurnPelvis(Pose, MeshToWorld, Goals, Config, DeltaTime);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(TurnLegs); ++Index)
		{
			ApplyTurnLegPose(Pose, TurnLegs[Index], MeshToWorld, Goals[Index]);
		}
	}

	if (Zombie.UsesLocomotionFootPlant() && bContinuousPose && !bStationary && SwingLeg == INDEX_NONE
		&& TurnPelvisDrop <= UE_KINDA_SMALL_NUMBER)
	{
		UpdateWalkPlants(Pose, MeshToWorld, Zombie, AnimatedFeet, Floor.HitResult.ImpactPoint,
			Floor.HitResult.ImpactNormal, DeltaTime);
	}
	else
	{
		ResetWalkPlants();
	}

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(TurnLegs); ++Index)
	{
		PreviousFeet[Index] = Pose[TurnLegs[Index].Plant] * MeshToWorld;
	}
	PreviousYaw = Yaw;
	PreviousPoseTime = Now;
	PreviousMeshLocation = MeshLocation;
	bHasPreviousPose = true;
}

void UASZombieEliteAnimInstance::ResetWalkPlants()
{
	for (FWalkFootPlant& Foot : WalkFeet)
	{
		Foot = FWalkFootPlant();
	}
}

void UASZombieEliteAnimInstance::UpdateWalkPlants(TArray<FTransform>& Pose, const FTransform& MeshToWorld,
	const AASZombieEliteCharacter& Zombie, const FTransform (&AnimatedFeet)[2], const FVector& FloorPoint,
	const FVector& FloorNormal, const float DeltaTime)
{
	const FASZombieEliteLocomotionConfig& Config = Zombie.LocomotionConfig;
	const FTransform ActorToWorld = Zombie.GetActorTransform();
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(WalkFeet); ++Index)
	{
		FWalkFootPlant& Foot = WalkFeet[Index];
		const FTurnLeg& Leg = TurnLegs[Index];
		const FVector Raw = AnimatedFeet[Index].GetLocation();
		const FVector2D RawXY(Raw.X, Raw.Y);
		const double RawForward = ActorToWorld.InverseTransformPositionNoScale(Raw).X;
		const double RawHeight = Raw.Z - GetPlantHeight(Raw, FloorPoint, FloorNormal, Leg.SoleOffset, MeshToWorld);

		if (DeltaTime > UE_KINDA_SMALL_NUMBER || !Foot.bHasRawSample)
		{
			if (Foot.bHasRawSample)
			{
				const double ForwardSpeed = (RawForward - Foot.PreviousRawForward) / DeltaTime;
				const double VerticalSpeed = (RawHeight - Foot.PreviousRawHeight) / DeltaTime;
				const bool bNearGround = FMath::Abs(RawHeight) <= Config.WalkPlantMaxHeight;
				const bool bStance = bNearGround && ForwardSpeed <= -Config.WalkPlantMinBackwardSpeed
					&& FMath::Abs(VerticalSpeed) <= Config.WalkPlantMaxVerticalSpeed;
				if (bStance && !Foot.bPlanted)
				{
					// Preserve the current correction if a stance is detected again during release.
					Foot.Anchor = FMath::Lerp(RawXY, Foot.Anchor, Foot.Weight);
				}
				Foot.bPlanted = bStance;
				const float BlendTime = bStance ? Config.WalkPlantBlendInTime : Config.WalkPlantBlendOutTime;
				Foot.Weight = FMath::FInterpConstantTo(Foot.Weight, bStance ? 1.0f : 0.0f,
					DeltaTime, 1.0f / FMath::Max(BlendTime, UE_KINDA_SMALL_NUMBER));
			}
			Foot.PreviousRawForward = RawForward;
			Foot.PreviousRawHeight = RawHeight;
			Foot.bHasRawSample = true;
		}

		if (Foot.Weight > 0.0f)
		{
			FVector2D Correction = (Foot.Anchor - RawXY).GetClampedToMaxSize(Config.WalkPlantMaxCorrection);
			Correction *= FMath::SmoothStep(0.0f, 1.0f, Foot.Weight);
			Correction = ClampWalkCorrection(Pose, Leg, MeshToWorld, Correction);
			if (!Correction.IsNearlyZero())
			{
				FTransform PlantGoal = AnimatedFeet[Index];
				PlantGoal.AddToTranslation(FVector(Correction.X, Correction.Y, 0.0));
				ApplyTurnLegPose(Pose, Leg, MeshToWorld, PlantGoal);
			}
		}
	}
}

FVector2D UASZombieEliteAnimInstance::ClampWalkCorrection(const TArray<FTransform>& Pose, const FTurnLeg& Leg,
	const FTransform& MeshToWorld, const FVector2D& Correction) const
{
	const FVector Thigh = MeshToWorld.TransformPosition(Pose[Leg.Thigh].GetLocation());
	const FVector Calf = MeshToWorld.TransformPosition(Pose[Leg.Calf].GetLocation());
	const FVector Ankle = MeshToWorld.TransformPosition(Pose[Leg.Foot].GetLocation());
	const double Reach = FVector::Distance(Thigh, Calf) + FVector::Distance(Calf, Ankle);
	const FVector LegOffset = Ankle - Thigh;
	const double PlanarReach = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Reach) - FMath::Square(LegOffset.Z)));
	const FVector2D RawPlanar(LegOffset.X, LegOffset.Y);
	// Keep the goal within the leg's reach at the original ankle height.
	return (RawPlanar + Correction).GetClampedToMaxSize(PlanarReach) - RawPlanar;
}

void UASZombieEliteAnimInstance::GroundTurnFoot(FTransform& Foot, const FTurnLeg& Leg,
	const FTransform& MeshToWorld, const FVector& FloorPoint, const FVector& FloorNormal) const
{
	FVector Position = Foot.GetLocation();
	Position.Z = GetPlantHeight(Position, FloorPoint, FloorNormal, Leg.SoleOffset, MeshToWorld);
	Foot.SetLocation(Position);

	// Keep the authored foot heading while orienting its reference sole to the walking surface.
	const FQuat Sole = Foot.GetRotation() * Leg.ReferencePlantRotation.Inverse();
	const FQuat Flatten = FQuat::FindBetweenNormals(Sole.GetUpVector(), FloorNormal);
	Foot.SetRotation(Flatten * Foot.GetRotation());
}

void UASZombieEliteAnimInstance::UpdateTurnPelvis(TArray<FTransform>& Pose, const FTransform& MeshToWorld,
	const FTransform (&PlantGoals)[2], const FASZombieEliteLocomotionConfig& Config, const float DeltaTime)
{
	double RequiredDrop = 0.0;
	if (SwingLeg != INDEX_NONE && !TurnPelvisBones.IsEmpty())
	{
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(TurnLegs); ++Index)
		{
			const FTurnLeg& Leg = TurnLegs[Index];
			const FVector Thigh = MeshToWorld.TransformPosition(Pose[Leg.Thigh].GetLocation());
			const FVector Calf = MeshToWorld.TransformPosition(Pose[Leg.Calf].GetLocation());
			const FVector Foot = MeshToWorld.TransformPosition(Pose[Leg.Foot].GetLocation());
			const double Reach = (FVector::Distance(Thigh, Calf) + FVector::Distance(Calf, Foot))
				* (1.0 - Config.TurnLegReachReserve);
			const FTransform FootToPlant = Pose[Leg.Foot].GetRelativeTransform(Pose[Leg.Plant]);
			const FVector Ankle = (FootToPlant * PlantGoals[Index]).GetLocation();
			const FVector Offset = Thigh - Ankle;
			const double AvailableHeight = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Reach) - Offset.SizeSquared2D()));
			RequiredDrop = FMath::Max(RequiredDrop, Offset.Z - AvailableHeight);
		}
	}
	const double DropLimit = FMath::Max(0.0f, Config.TurnPelvisDropLimit);
	RequiredDrop = FMath::Min(RequiredDrop, DropLimit * MoveBlendWeight);
	const double ReleasePerSecond = DropLimit / FMath::Max(Config.TurnStepSettleTime, UE_KINDA_SMALL_NUMBER);
	TurnPelvisDrop = FMath::Max(RequiredDrop, TurnPelvisDrop - DeltaTime * ReleasePerSecond);
	if (TurnPelvisDrop <= UE_KINDA_SMALL_NUMBER)
	{
		return;
	}
	const FVector PoseOffset = MeshToWorld.InverseTransformVector(FVector::DownVector * TurnPelvisDrop);
	for (const int32 Bone : TurnPelvisBones)
	{
		if (Pose.IsValidIndex(Bone))
		{
			Pose[Bone].AddToTranslation(PoseOffset);
		}
	}
}

void UASZombieEliteAnimInstance::ApplyTurnLegPose(TArray<FTransform>& Pose, const FTurnLeg& Leg,
	const FTransform& MeshToWorld, const FTransform& PlantGoal) const
{
	const int32 Chain[] = {Leg.Thigh, Leg.Calf, Leg.Foot};
	FTransform Solved[] = {Pose[Leg.Thigh], Pose[Leg.Calf], Pose[Leg.Foot]};
	const FTransform FootToPlant = Pose[Leg.Foot].GetRelativeTransform(Pose[Leg.Plant]);
	const FTransform GoalFoot = FootToPlant * PlantGoal.GetRelativeTransform(MeshToWorld);
	AnimationCore::SolveTwoBoneIK(Solved[0], Solved[1], Solved[2], Solved[1].GetLocation(),
		GoalFoot.GetLocation(), false, 1.0, 1.0);
	Solved[2].SetRotation(GoalFoot.GetRotation());

	for (const TPair<int32, int32>& Bone : Leg.Descendants)
	{
		if (Pose.IsValidIndex(Bone.Key))
		{
			const int32 Link = Bone.Value == Leg.Foot ? 2 : (Bone.Value == Leg.Calf ? 1 : 0);
			Pose[Bone.Key] = Pose[Bone.Key].GetRelativeTransform(Pose[Bone.Value]) * Solved[Link];
		}
	}
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Chain); ++Index)
	{
		Pose[Chain[Index]] = Solved[Index];
	}
}
