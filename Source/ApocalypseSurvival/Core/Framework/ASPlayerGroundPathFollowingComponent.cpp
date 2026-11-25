#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"

#include "Characters/ASCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/Framework/ASPlayerGroundMoveNavigation.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "NavigationData.h"
#include "NavMesh/NavMeshPath.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASPlayerGroundPathFollowingComponent)

namespace
{
	namespace GroundNavigation = ASPlayerGroundMoveNavigation;
	using GroundNavigation::SharpCornerDirectionDot;
	using ASMassMonsterBodyCollision::FBody;

	constexpr double ForwardCheckInterval = 0.075;
	constexpr double TwoWaypointCheckInterval = 0.15;
	constexpr double LookAheadSeconds = 0.25;
	constexpr double MaxBlockedSeconds = 0.75;
	constexpr double NearContactDistance = 2.0;
	constexpr float DirectArrivalRadius = 2.0f;
	constexpr double WallProbeDistance = 16.0;
	constexpr double DetourWaypointRadius = 12.0;
	constexpr float DetourProjectionExtent = 16.0f;
	// Leave enough time to change sides before the next periodic clearance check is needed.
	constexpr double DetourTurnPredictionSeconds = 0.20;
	constexpr double DetourExitExtensionInRadii = 2.5;
	constexpr int32 DetourExitRefinementSteps = 5;
	constexpr double GroundGoalHeightTolerance = 10.0;
	constexpr double DebugSampleInterval = 0.25;
	constexpr double GroundWaypointReachRadius = 0.25;

	bool HasVisibleContact(const UASMassMonsterTargetQuerySubsystem* Monsters, const FBody& Body,
		const FVector& Delta)
	{
		double Time = 1.0;
		FVector Normal;
		return Monsters && Monsters->FindVisibleBodyContact(Body, Delta, Time, Normal);
	}

	bool CanTraverseDetourLeg(const GroundNavigation::FContext& Context, const FBody& Body,
		const FVector& Start, const FVector& End, const UASMassMonsterTargetQuerySubsystem* Monsters, bool bRequireNavigation)
	{
		const FBody BodyAtStart{Start, Body.Radius, Body.Height};
		const bool bBodyClear = !HasVisibleContact(Monsters, BodyAtStart, End - Start);
		const bool bClear = bBodyClear && GroundNavigation::HasClearGroundSegment(Context, Start, End, true, bRequireNavigation);
		if (!bClear && Context.DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, VeryVerbose, TEXT("GroundMove click=%u event=detour_leg_rejected start=%s end=%s visible_body_clear=%d"),
				Context.DebugClickId, *Start.ToCompactString(), *End.ToCompactString(), bBodyClear);
		}
		return bClear;
	}

	double DetourBrakingDistance(const UCharacterMovementComponent& Movement)
	{
		return FMath::Max(2.0 * DetourWaypointRadius,
			static_cast<double>(Movement.GetPathFollowingBrakingDistance(Movement.GetMaxSpeed())));
	}

	bool HasContactDuringDetourTurn(const GroundNavigation::FContext& Context, const FBody& Body,
		const FVector& End, const UASMassMonsterTargetQuerySubsystem* Monsters, double InputMagnitude)
	{
		const UCharacterMovementComponent& Movement = *Context.Movement;
		const double FrameSeconds = FMath::Clamp(static_cast<double>(Context.World->GetDeltaSeconds()), 1.0 / 120.0, 1.0 / 30.0);
		const int32 StepCount = FMath::CeilToInt(DetourTurnPredictionSeconds / FrameSeconds);
		const double StepSeconds = DetourTurnPredictionSeconds / StepCount;
		const double BrakingDistance = DetourBrakingDistance(Movement);
		FVector Velocity(Movement.Velocity.X, Movement.Velocity.Y, 0.0);
		FVector Feet = Body.Base;
	TArray<FVector, TInlineAllocator<24>> Steps;
		// Approximate the short grounded turn using the same input strength and movement settings.
		// The real CharacterMovement tick still produces and replicates the acceleration.
		for (int32 Index = 0; Index < StepCount; ++Index)
		{
			const FVector ToTarget = End - Feet;
			const FVector Direction = ToTarget.GetSafeNormal2D();
			const double Strength = InputMagnitude * FMath::Min(1.0, ToTarget.Size2D() / BrakingDistance);
			const double InputSpeed = FMath::Max(Movement.GetMaxSpeed() * Strength, static_cast<double>(Movement.GetMinAnalogSpeed()));
			const double Speed = Velocity.Size2D();
			if (Speed > InputSpeed * 1.005)
			{
				const double BrakingFriction = Movement.bUseSeparateBrakingFriction ? Movement.BrakingFriction : Movement.GroundFriction;
				const double Deceleration = Movement.GetMaxBrakingDeceleration() + BrakingFriction * Movement.BrakingFrictionFactor * Speed;
				const double MinimumSpeed = FVector::DotProduct(Direction, Velocity) > 0.0 ? InputSpeed : 0.0;
				Velocity *= FMath::Max(MinimumSpeed, Speed - Deceleration * StepSeconds) / Speed;
			}
			else
			{
				Velocity = FMath::Lerp(Velocity, Direction * Speed, FMath::Min(Movement.GroundFriction * StepSeconds, 1.0));
			}
			const double SpeedLimit = FMath::Max(InputSpeed, Velocity.Size2D());
			Velocity = (Velocity + Direction * (Movement.GetMaxAcceleration() * Strength * StepSeconds)).GetClampedToMaxSize(SpeedLimit);
			const FVector& Step = Steps.Add_GetRef(Velocity * StepSeconds);
			Feet += Step;
		}
		return Monsters->HasVisibleBodyContactDuringTurn(Body, Steps, StepSeconds);
	}

	bool CanStartDetourLeg(const GroundNavigation::FContext& Context, const FBody& Body,
		const FVector& End, const UASMassMonsterTargetQuerySubsystem* Monsters, bool bRequireNavigation, double InputMagnitude)
	{
		const bool bBodyClear = !HasVisibleContact(Monsters, Body, End - Body.Base);
		if (!bBodyClear || !GroundNavigation::HasClearGroundDeparture(Context, End, true, bRequireNavigation))
		{
			if (Context.DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
			{
				UE_LOG(LogASGroundMoveNavigation, VeryVerbose, TEXT("GroundMove click=%u event=detour_entry_rejected start=%s end=%s visible_body_clear=%d"),
					Context.DebugClickId, *Body.Base.ToCompactString(), *End.ToCompactString(), bBodyClear);
			}
			return false;
		}
		const bool bPredictedContact = Monsters && HasContactDuringDetourTurn(Context, Body, End, Monsters, InputMagnitude);
		if (bPredictedContact && Context.DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Verbose, TEXT("GroundMove click=%u event=detour_turn_contact start=%s target=%s velocity=%s"),
				Context.DebugClickId, *Body.Base.ToCompactString(), *End.ToCompactString(), *Context.Movement->Velocity.ToCompactString());
		}
		return !bPredictedContact;
	}

	bool FindDetourFeet(const GroundNavigation::FContext& Context, const FVector& Guess,
		float VerticalExtent, FVector& OutFeet, bool bRequireNavigation)
	{
		if (!bRequireNavigation)
		{
			return GroundNavigation::FindStandingFeet(Context, Guess, OutFeet, true)
				&& FMath::Abs(OutFeet.Z - Guess.Z) <= VerticalExtent;
		}
		FNavLocation Projected;
		return GroundNavigation::ProjectGround(Context, Guess, Projected, DetourProjectionExtent, VerticalExtent)
			&& FVector::DistSquared2D(Guess, Projected.Location) <= FMath::Square(DetourProjectionExtent)
			&& GroundNavigation::FindStandingFeet(Context, Projected.Location, OutFeet, true);
	}
}

void UASPlayerGroundPathFollowingComponent::OnRegister()
{
	Super::OnRegister();
	PostProcessMove.BindUObject(this, &UASPlayerGroundPathFollowingComponent::AdjustGroundMoveInput);
	OnRequestFinished.AddUObject(this, &UASPlayerGroundPathFollowingComponent::HandleRequestFinished);
}

void UASPlayerGroundPathFollowingComponent::OnUnregister()
{
	AbortGroundMove();
	if (PostProcessMove.IsBoundToObject(this))
	{
		PostProcessMove.Unbind();
	}
	OnRequestFinished.RemoveAll(this);
	ClearGroundMove();
	Super::OnUnregister();
}

void UASPlayerGroundPathFollowingComponent::Cleanup()
{
	ClearGroundMove();
	Super::Cleanup();
}

FAIRequestID UASPlayerGroundPathFollowingComponent::RequestGroundMove(const FAIMoveRequest& MoveRequest,
	const FNavPathSharedPtr& InPath, const FNavLocation& Destination, uint32 DebugClickId, bool bHeldRetarget)
{
	return RequestGroundMoveInternal(MoveRequest, InPath, Destination, false, DebugClickId, bHeldRetarget);
}

FAIRequestID UASPlayerGroundPathFollowingComponent::RequestDirectGroundMove(const TArray<FVector>& Points, uint32 DebugClickId,
	bool bHeldRetarget)
{
	const AController* Controller = Cast<AController>(GetOwner());
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	const bool bAllowed = IsPathFollowingAllowed();
	if (!Character || !Controller->IsLocalController() || !bAllowed || Points.Num() < 2
		|| Points.ContainsByPredicate([](const FVector& Point) { return Point.ContainsNaN(); }))
	{
		if (DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u event=request_rejected mode=direct allowed=%d pawn=%s points=%d"),
				DebugClickId, bAllowed, *GetNameSafe(Character), Points.Num());
		}
		return FAIRequestID::InvalidRequest;
	}
	const FVector Start = NavMovementInterface->GetFeetLocation();
	const FVector& Goal = Points.Last();
	if (!Points[0].Equals(Start, UE_KINDA_SMALL_NUMBER))
	{
		if (DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u event=request_rejected mode=direct reason=start_mismatch feet=%s path_start=%s"),
				DebugClickId, *Start.ToCompactString(), *Points[0].ToCompactString());
		}
		return FAIRequestID::InvalidRequest;
	}
	if (Points.Num() == 2 && GroundNavigation::CanArriveDirect(
		GroundNavigation::FContext(*Character, *Controller), Goal, DirectArrivalRadius))
	{
		const FAIRequestID RequestId = RequestMoveWithImmediateFinish(EPathFollowingResult::Success);
		if (DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u request=%u event=finished mode=direct result=already_at_goal elapsed=0 feet=%s goal=%s"),
				DebugClickId, RequestId.GetID(), *Start.ToCompactString(), *Goal.ToCompactString());
		}
		return RequestId;
	}

	FAIMoveRequest Request(Goal);
	Request.SetUsePathfinding(false);
	Request.SetProjectGoalLocation(false);
	Request.SetReachTestIncludesAgentRadius(false);
	Request.SetReachTestIncludesGoalRadius(false);
	Request.SetAcceptanceRadius(DirectArrivalRadius);
	const FNavPathSharedPtr DirectPath = MakeShared<FNavigationPath, ESPMode::ThreadSafe>(Points);
	return RequestGroundMoveInternal(Request, DirectPath, FNavLocation(Goal), true, DebugClickId, bHeldRetarget);
}

FAIRequestID UASPlayerGroundPathFollowingComponent::RequestGroundMoveInternal(const FAIMoveRequest& MoveRequest,
	const FNavPathSharedPtr& InPath, const FNavLocation& Destination, bool bDirect, uint32 DebugClickId, bool bHeldRetarget)
{
	const AController* Controller = Cast<AController>(GetOwner());
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	const bool bLogRequest = DebugClickId != 0 && GroundNavigation::IsDiagnosticsEnabled();
	const TCHAR* Mode = bDirect ? TEXT("direct") : TEXT("nav");
	if (!Character || !Controller->IsLocalController() || !IsPathFollowingAllowed()
		|| !InPath.IsValid() || !InPath->IsValid() || InPath->IsPartial())
	{
		if (bLogRequest)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u event=request_rejected mode=%s pawn=%s local=%d allowed=%d valid_path=%d partial=%d"),
				DebugClickId, Mode, *GetNameSafe(Character), Controller && Controller->IsLocalController(),
				IsPathFollowingAllowed(), InPath.IsValid() && InPath->IsValid(), InPath.IsValid() && InPath->IsPartial());
		}
		return FAIRequestID::InvalidRequest;
	}

	// RequestMove can finish the old request synchronously before installing the new ID.
	TOptional<FDetour> PreviousDetour;
	FVector PreviousDirection = FVector::ZeroVector;
	const FAIRequestID PreviousRequest = GroundRequestId;
	if (bHeldRetarget && Detour.IsSet() && HasActiveGroundMove() && GroundCharacter.Get() == Character
		&& bDirectGroundMove == bDirect && !DeferredFinish.RequestId.IsValid() && BlockedSince < 0.0
		&& CanSteer(Character->GetCharacterMovement()))
	{
		PreviousDetour = Detour;
		PreviousDirection = (GetCurrentTargetLocation() - *Path->GetPathPointLocation(MoveSegmentStartIndex)).GetSafeNormal2D();
	}
	InPath->EnableRecalculationOnInvalidation(!bDirect);
	FAIRequestID RequestId;
	{
		const TGuardValue<const FNavigationPath*> StartAtFirstPoint(ValidatedGroundPathStart, InPath.Get());
		RequestId = RequestMove(MoveRequest, InPath);
	}
	if (!RequestId.IsValid() || RequestId != GetCurrentRequestId())
	{
		if (bLogRequest)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u event=request_rejected mode=%s request=%u active_request=%u status=%s"),
				DebugClickId, Mode, RequestId.GetID(), GetCurrentRequestId().GetID(), *GetStatusDesc());
		}
		return FAIRequestID::InvalidRequest;
	}
	if (Controller->GetPawn() != Character)
	{
		AbortMove(*this, FPathFollowingResultFlags::OwnerFinished, RequestId);
		return FAIRequestID::InvalidRequest;
	}

	++GroundMoveGeneration;
	ClearSteering();
	DeferredFinish = {};
	GroundRequestId = RequestId;
	GroundCharacter = Character;
	GroundDestination = Destination;
	bDirectGroundMove = bDirect;
	GroundDebugClickId = DebugClickId;
	if (bDirectGroundMove)
	{
		ResetDirectProgress();
	}
	if (PreviousDetour.IsSet())
	{
		const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		const bool bContinued = CanSteer(Movement) && TryContinueHeldDetour(*PreviousDetour, PreviousDirection,
			GroundNavigation::FContext(*Character, *Controller, DebugClickId), *Movement);
		if (bLogRequest)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u request=%u event=held_detour_revalidated previous=%u kept=%d rejoining=%d waypoints=%d"),
				DebugClickId, RequestId.GetID(), PreviousRequest.GetID(), bContinued, PreviousDetour->IsRejoining(),
				PreviousDetour->Waypoints.Num());
		}
	}
	if (bLogRequest)
	{
		GroundDebugStartTime = GetWorld()->GetTimeSeconds();
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("GroundMove click=%u request=%u event=accepted mode=%s pawn=%s role=%d status=%s nav=%s points=%d path_start=%s path_end=%s goal=%s goal_node=%llu"),
			GroundDebugClickId, RequestId.GetID(), Mode, *GetNameSafe(Character), static_cast<int32>(Character->GetLocalRole()),
			*GetStatusDesc(), *GetNameSafe(InPath->GetNavigationDataUsed()), InPath->GetPathPoints().Num(),
			*InPath->GetStartLocation().ToCompactString(), *InPath->GetEndLocation().ToCompactString(),
			*Destination.Location.ToCompactString(), static_cast<uint64>(Destination.NodeRef));
	}
	return RequestId;
}

bool UASPlayerGroundPathFollowingComponent::IsFollowingGroundGoal(const FVector& Goal, bool bDirect) const
{
	return HasActiveGroundMove() && GetStatus() == EPathFollowingStatus::Moving && bDirectGroundMove == bDirect
		&& Path.IsValid() && Path->IsValid() && !Path->IsPartial()
		&& !DeferredFinish.RequestId.IsValid()
		&& FVector::DistSquared2D(Goal, GroundDestination.Location) <= FMath::Square(GroundNavigation::AcceptanceRadius)
		&& FMath::Abs(Goal.Z - GroundDestination.Location.Z) <= GroundGoalHeightTolerance;
}

bool UASPlayerGroundPathFollowingComponent::IsTraversingGroundMoveLink() const
{
	return HasActiveGroundMove() && HasStartedNavLinkMove();
}

uint32 UASPlayerGroundPathFollowingComponent::GetActiveDebugClickId() const
{
	return HasActiveGroundMove() ? GroundDebugClickId : 0;
}

bool UASPlayerGroundPathFollowingComponent::HasActiveGroundMove() const
{
	return GroundRequestId.IsValid() && GroundRequestId == GetCurrentRequestId()
		&& GetStatus() != EPathFollowingStatus::Idle;
}

bool UASPlayerGroundPathFollowingComponent::CanReachGroundDestination(const FNavLocation& Destination) const
{
	const AController* Controller = Cast<AController>(GetOwner());
	ACharacter* Character = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
	return Character && GroundNavigation::CanArrive(GroundNavigation::FContext(*Character, *Controller), Destination);
}

void UASPlayerGroundPathFollowingComponent::AbortGroundMove()
{
	if (HasActiveGroundMove())
	{
		AbortMove(*this, FPathFollowingResultFlags::MovementStop, GroundRequestId);
	}
}

void UASPlayerGroundPathFollowingComponent::OnNewPawn(APawn* NewPawn)
{
	if (GroundCharacter.Get() != NewPawn)
	{
		AbortGroundMove();
	}
	Super::OnNewPawn(NewPawn);
}

void UASPlayerGroundPathFollowingComponent::HandleRequestFinished(FAIRequestID RequestId,
	const FPathFollowingResult& Result)
{
	if (GroundRequestId == RequestId)
	{
		const UWorld* World = GetWorld();
		if (World && GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			const ACharacter* Character = GroundCharacter.Get();
			const FVector Feet = Character ? Character->GetNavAgentLocation() : FVector::ZeroVector;
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u request=%u event=finished mode=%s result=%s elapsed=%.3f feet=%s goal=%s remaining_2d=%.1f"),
				GroundDebugClickId, RequestId.GetID(), bDirectGroundMove ? TEXT("direct") : TEXT("nav"), *Result.ToString(),
				World->GetTimeSeconds() - GroundDebugStartTime, *Feet.ToCompactString(),
				*GroundDestination.Location.ToCompactString(), FVector::Dist2D(Feet, GroundDestination.Location));
		}
		ClearGroundMove();
	}
}

bool UASPlayerGroundPathFollowingComponent::HandlePathUpdateEvent()
{
	if (!HasActiveGroundMove() || bDirectGroundMove)
	{
		return Super::HandlePathUpdateEvent();
	}

	ACharacter* Character = GroundCharacter.Get();
	const bool bValidUpdate = Character && GroundNavigation::PreparePath(
		GroundNavigation::FContext(*Character, *GetOwner(), GroundDebugClickId), Path, GroundDestination);
	if (GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
	{
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("GroundMove click=%u request=%u event=path_updated valid=%d status=%s points=%d"),
			GroundDebugClickId, GroundRequestId.GetID(), bValidUpdate, *GetStatusDesc(),
			Path.IsValid() ? Path->GetPathPoints().Num() : 0);
	}
	if (!bValidUpdate)
	{
		return false;
	}

	ClearSteering();
	DeferredFinish = {};
	const TGuardValue<const FNavigationPath*> StartAtFirstPoint(ValidatedGroundPathStart,
		HasStartedNavLinkMove() ? nullptr : Path.Get());
	return Super::HandlePathUpdateEvent();
}

int32 UASPlayerGroundPathFollowingComponent::DetermineStartingPathPoint(const FNavigationPath* ConsideredPath) const
{
	if (ConsideredPath && ConsideredPath == ValidatedGroundPathStart && ConsideredPath->IsValid())
	{
		return 0;
	}
	return Super::DetermineStartingPathPoint(ConsideredPath);
}

void UASPlayerGroundPathFollowingComponent::SetMoveSegment(int32 SegmentStartIndex)
{
	const int32 PreviousStartIndex = MoveSegmentStartIndex;
	const int32 PreviousEndIndex = MoveSegmentEndIndex;
	Super::SetMoveSegment(SegmentStartIndex);
	if (HasActiveGroundMove() && (PreviousStartIndex != MoveSegmentStartIndex
		|| PreviousEndIndex != MoveSegmentEndIndex))
	{
		ClearSteering();
		if (bDirectGroundMove)
		{
			ResetDirectProgress();
		}
	}
}

void UASPlayerGroundPathFollowingComponent::UpdatePathSegment()
{
	if (HasActiveGroundMove())
	{
		if (DeferredFinish.RequestId.IsValid())
		{
			return;
		}
		// Recast reuses this path instance for its native repath. Avoid progressing along stale
		// segments while it is pending, except while the engine is finishing an active link.
		if (Path.IsValid() && !Path->IsValid() && Path->IsWaitingForRepath()
			&& !HasStartedNavLinkMove() && !IsCurrentSegmentNavigationLink())
		{
			ClearSteering();
			return;
		}
	}
	Super::UpdatePathSegment();
}

void UASPlayerGroundPathFollowingComponent::FollowPathSegment(float DeltaTime)
{
	if (!HasActiveGroundMove() || (!DeferredFinish.RequestId.IsValid() && Path.IsValid()
		&& (Path->IsValid() || HasStartedNavLinkMove() || IsCurrentSegmentNavigationLink())))
	{
		Super::FollowPathSegment(DeltaTime);
	}
}

bool UASPlayerGroundPathFollowingComponent::UpdateBlockDetection()
{
	if (HasActiveGroundMove() && (bDirectGroundMove || BlockedSince >= 0.0))
	{
		return false;
	}
	return Super::UpdateBlockDetection();
}

bool UASPlayerGroundPathFollowingComponent::HasReachedCurrentTarget(const FVector& CurrentLocation) const
{
	if (!HasActiveGroundMove())
	{
		return Super::HasReachedCurrentTarget(CurrentLocation);
	}
	if (Detour.IsSet())
	{
		if (Detour->Waypoints.Num() == 2 && (!Detour->IsRejoining()
			|| FVector::DistSquared2D(CurrentLocation, Detour->Rejoin) > FMath::Square(DetourWaypointRadius)))
		{
			// Passing the native corner longitudinally does not complete the detour's return leg.
			return false;
		}
		return Super::HasReachedCurrentTarget(CurrentLocation);
	}

	const ACharacter* Character = GroundCharacter.Get();
	const auto* Movement = Character ? Cast<UASCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	if (!CanSteer(Movement) || !Movement->CanUseGroundPathSteering())
	{
		return Super::HasReachedCurrentTarget(CurrentLocation);
	}

	// Only turn after reaching the point used to validate the outgoing segment.
	// The movement simulation caps the final step to this waypoint without braking.
	const FVector ToWaypoint = GetCurrentTargetLocation() - CurrentLocation;
	if (ToWaypoint.SizeSquared2D() > FMath::Square(GroundWaypointReachRadius)
		|| FMath::Abs(ToWaypoint.Z) > Movement->MaxStepHeight + GroundGoalHeightTolerance)
	{
		return false;
	}
	if (GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
	{
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("GroundMove click=%u request=%u event=waypoint_reached waypoint=%d feet=%s target=%s offset_2d=%.2f speed=%.1f"),
			GroundDebugClickId, GroundRequestId.GetID(), MoveSegmentEndIndex, *CurrentLocation.ToCompactString(),
			*GetCurrentTargetLocation().ToCompactString(), ToWaypoint.Size2D(), Movement->Velocity.Size2D());
	}
	return true;
}

bool UASPlayerGroundPathFollowingComponent::HasReachedDestination(const FVector& CurrentLocation) const
{
	if (!HasActiveGroundMove())
	{
		return Super::HasReachedDestination(CurrentLocation);
	}
	if (bDirectGroundMove)
	{
		ACharacter* Character = GroundCharacter.Get();
		return IsFinalGroundSegment() && Character && CanSteer(Character->GetCharacterMovement())
			&& GroundNavigation::CanArriveDirect(GroundNavigation::FContext(*Character, *GetOwner()),
				GroundDestination.Location, DirectArrivalRadius);
	}
	return Path.IsValid() && Path->IsValid() && !Path->IsPartial() && IsFinalGroundSegment()
		&& !IsCurrentSegmentNavigationLink() && Super::HasReachedDestination(CurrentLocation)
		&& CanReachGroundDestination(GroundDestination);
}

bool UASPlayerGroundPathFollowingComponent::IsFinalGroundSegment() const
{
	return Path.IsValid() && MoveSegmentEndIndex == Path->GetPathPoints().Num() - 1;
}

bool UASPlayerGroundPathFollowingComponent::CanSteer(const UCharacterMovementComponent* Movement) const
{
	if (!Movement || GetStatus() != EPathFollowingStatus::Moving || !Movement->IsMovingOnGround()
		|| Movement->HasAnimRootMotion() || Movement->HasRootMotionSources()
		|| !Movement->UseAccelerationForPathFollowing() || Movement->IsMoveInputIgnored()
		|| !Path.IsValid() || !Path->IsValid() || HasStartedNavLinkMove() || IsCurrentSegmentNavigationLink())
	{
		return false;
	}
	const TArray<FNavPathPoint>& Points = Path->GetPathPoints();
	if (!Points.IsValidIndex(MoveSegmentStartIndex) || !Points.IsValidIndex(MoveSegmentEndIndex))
	{
		return false;
	}
	const FNavPathPoint& Target = Points[MoveSegmentEndIndex];
	return Target.CustomNavLinkId == FNavLinkId::Invalid && !FNavMeshNodeFlags(Target.Flags).IsNavLink();
}

void UASPlayerGroundPathFollowingComponent::AdjustGroundMoveInput(UPathFollowingComponent* /*FollowingComponent*/,
	FVector& MoveInput)
{
	if (!HasActiveGroundMove())
	{
		return;
	}
	ACharacter* Character = GroundCharacter.Get();
	UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	auto* GroundMovement = Cast<UASCharacterMovementComponent>(Movement);
	if (GroundMovement)
	{
		GroundMovement->SetGroundPathSteering(false);
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bLogProgress = ShouldLogGroundProgress(Now);
	const FVector OriginalInput = bLogProgress ? MoveInput : FVector::ZeroVector;
	if (!CanSteer(Movement))
	{
		ClearSteering();
		if (bDirectGroundMove)
		{
			MoveInput = FVector::ZeroVector;
			DirectLastProgressTime = Now;
		}
		if (bLogProgress)
		{
			LogGroundProgress(Movement, TEXT("steering_unavailable"), OriginalInput, MoveInput);
		}
		return;
	}
	if (bDirectGroundMove)
	{
		AdjustDirectGroundMoveInput(*Movement, MoveInput);
	}

	const double InputMagnitude = MoveInput.Size();
	const FVector Feet = Movement->GetFeetLocation();
	UpdateDetourPhase(Feet);
	const bool bWaitLimitReached = BlockedSince >= 0.0 && Now - BlockedSince >= MaxBlockedSeconds;
	if (Now >= NextForwardCheck || bWaitLimitReached)
	{
		const GroundNavigation::FContext Context(*Character, *GetOwner(), GroundDebugClickId);
		if (bDirectGroundMove ? Context.HasPhysicalContext() : Context.IsValid())
		{
			const auto* Monsters = GroundNavigation::CanCollideWithMass(Context)
				? Context.World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
			EvaluateGroundMove(Context, *Movement, Monsters, InputMagnitude, Now);
		}
		else
		{
			ClearSteering();
		}
		NextForwardCheck = Now + ForwardCheckInterval;
	}

	bool bInstantTurn = false;
	bool bClampAtWaypoint = false;
	if (BlockedSince >= 0.0)
	{
		MoveInput = FVector::ZeroVector;
		if (Now - BlockedSince >= MaxBlockedSeconds)
		{
			QueueBlockedFinish();
		}
	}
	else if (Detour.IsSet())
	{
		const FVector ToSteeringTarget = Detour->GetTarget() - Feet;
		const double BrakingDistance = DetourBrakingDistance(*Movement);
		const double SteeringScale = FMath::Min(1.0, ToSteeringTarget.Size2D() / BrakingDistance);
		// CharacterMovement still predicts and sends acceleration. Preserve the engine's braking magnitude.
		MoveInput = ToSteeringTarget.GetSafeNormal2D() * (InputMagnitude * SteeringScale);
	}
	else if (IsFinalGroundSegment()
		&& FVector::DistSquared2D(Feet, GetCurrentTargetLocation()) <= FMath::Square(NearContactDistance))
	{
		// An endpoint with no usable arrival should not keep alternating tiny, normalized inputs.
		MoveInput = FVector::ZeroVector;
	}
	else if (GroundMovement && GroundMovement->CanUseGroundPathSteering())
	{
		const FVector ToWaypoint = GetCurrentTargetLocation() - Feet;
		const double Distance = ToWaypoint.Size2D();
		double Strength = InputMagnitude;
		if (!IsFinalGroundSegment())
		{
			// Send the exact travel available on the current leg to the walking simulation.
			// This input strength encodes distance, so reaching the waypoint keeps the real speed.
			constexpr double EncodingDistance = UASCharacterMovementComponent::GroundPathWaypointEncodingDistance;
			bClampAtWaypoint = Distance < EncodingDistance;
			Strength = FMath::Min(1.0, Distance / EncodingDistance);
		}
		MoveInput = ToWaypoint.GetSafeNormal2D() * Strength;
		bInstantTurn = true;
	}
	if (bDirectGroundMove)
	{
		// A valid sidestep can briefly increase distance to the original waypoint.
		const double Distance = FVector::Dist2D(Feet, GetCurrentTargetLocation());
		if (Detour.IsSet() || BlockedSince >= 0.0 || DirectBestDistance - Distance >= NearContactDistance)
		{
			DirectBestDistance = Distance;
			DirectLastProgressTime = Now;
		}
		else if (Now - DirectLastProgressTime >= MaxBlockedSeconds)
		{
			MoveInput = FVector::ZeroVector;
			QueueBlockedFinish();
		}
	}
	if (bInstantTurn && !MoveInput.IsNearlyZero())
	{
		GroundMovement->SetGroundPathSteering(true, bClampAtWaypoint);
	}
	if (bLogProgress)
	{
		const TCHAR* State = bDirectGroundMove
			? (bClampAtWaypoint ? TEXT("direct_waypoint") : TEXT("direct"))
			: (bClampAtWaypoint ? TEXT("nav_waypoint") : TEXT("nav"));
		LogGroundProgress(Movement, State, OriginalInput, MoveInput);
	}
}

void UASPlayerGroundPathFollowingComponent::AdjustDirectGroundMoveInput(
	const UCharacterMovementComponent& Movement, FVector& MoveInput)
{
	const FVector ToTarget = GetCurrentTargetLocation() - Movement.GetFeetLocation();
	MoveInput = ToTarget.GetSafeNormal2D();
	if (!IsFinalGroundSegment()) return;

	const double Distance = ToTarget.Size2D();
	const double BrakingDistance = FMath::Max(2.0 * DirectArrivalRadius,
		static_cast<double>(Movement.GetPathFollowingBrakingDistance(Movement.GetMaxSpeed())));
	const double InputScale = FMath::Clamp(Distance / BrakingDistance, 0.1, 1.0);
	MoveInput *= InputScale;
}

void UASPlayerGroundPathFollowingComponent::ResetDirectProgress()
{
	DirectBestDistance = FVector::Dist2D(NavMovementInterface->GetFeetLocation(), GetCurrentTargetLocation());
	DirectLastProgressTime = GetWorld()->GetTimeSeconds();
}

void UASPlayerGroundPathFollowingComponent::FDetour::AdvancePastReachedWaypoints(const FVector& Feet)
{
	while (!IsRejoining() && FVector::DistSquared2D(Feet, GetTarget()) <= FMath::Square(DetourWaypointRadius))
	{
		++NextWaypoint;
	}
}

void UASPlayerGroundPathFollowingComponent::UpdateDetourPhase(const FVector& Feet)
{
	if (!Detour.IsSet())
	{
		return;
	}
	const int32 PreviousWaypoint = Detour->NextWaypoint;
	Detour->AdvancePastReachedWaypoints(Feet);
	if (Detour->IsRejoining() && FVector::DistSquared2D(Feet, Detour->Rejoin) <= FMath::Square(DetourWaypointRadius))
	{
		Detour.Reset();
		NextForwardCheck = 0.0;
	}
	else if (PreviousWaypoint != Detour->NextWaypoint)
	{
		NextForwardCheck = 0.0;
	}
}

bool UASPlayerGroundPathFollowingComponent::TryContinueHeldDetour(FDetour Previous, const FVector& PreviousDirection,
	const GroundNavigation::FContext& Context, const UCharacterMovementComponent& Movement)
{
	const bool bRequireNavigation = !bDirectGroundMove;
	if (!(bRequireNavigation ? Context.IsValid() : Context.HasPhysicalContext()))
	{
		return false;
	}

	const FVector SegmentStart = *Path->GetPathPointLocation(MoveSegmentStartIndex);
	const FVector SegmentDelta = GetCurrentTargetLocation() - SegmentStart;
	const double SegmentLength = SegmentDelta.Size2D();
	const FVector Direction = SegmentDelta.GetSafeNormal2D();
	if (SegmentLength <= UE_SMALL_NUMBER || FVector::DotProduct(PreviousDirection, Direction) < SharpCornerDirectionDot)
	{
		return false;
	}

	// A new first corner can shorten the segment without changing the side of the bypass.
	// Measure sideways drift separately from the distance trimmed off the end.
	const double AlongSegment = FVector::DotProduct(Previous.Rejoin - SegmentStart, Direction);
	const double RejoinAlong = FMath::Clamp(AlongSegment, 0.0, SegmentLength);
	const FVector Guess = SegmentStart + SegmentDelta * (RejoinAlong / SegmentLength);
	const double LateralDrift = FVector::Dist2D(Previous.Rejoin, SegmentStart + Direction * AlongSegment);
	const double OldToCandidate = FVector::Dist2D(Previous.Rejoin, Guess);
	const bool bTrimToCorner = AlongSegment > SegmentLength && !IsFinalGroundSegment();
	const FBody Body{Context.FeetLocation, Context.Capsule->GetScaledCapsuleRadius(),
		Context.Capsule->GetScaledCapsuleHalfHeight() * 2.0f};
	const auto* Monsters = GroundNavigation::CanCollideWithMass(Context)
		? Context.World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
	const float StepHeight = Movement.MaxStepHeight;
	// Keep the existing proximity rule at the segment start. At the far end, a forward trim is safe
	// only if the outstanding waypoints and their return to this first segment are still usable.
	const double RejoinDrift = bTrimToCorner ? LateralDrift : OldToCandidate;
	if (Context.DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
	{
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("GroundMove click=%u event=held_detour_rejoin old=%s candidate=%s target=%s lateral_cm=%.1f forward_trim_cm=%.1f old_to_candidate_cm=%.1f trim_to_corner=%d"),
			Context.DebugClickId, *Previous.Rejoin.ToCompactString(), *Guess.ToCompactString(), *Previous.GetTarget().ToCompactString(),
			LateralDrift, FMath::Max(0.0, AlongSegment - SegmentLength), OldToCandidate, bTrimToCorner);
	}
	if (!Monsters || RejoinDrift > Body.Radius
		|| FMath::Abs(Previous.Rejoin.Z - Guess.Z) > StepHeight
		|| !FindDetourFeet(Context, Guess, StepHeight, Previous.Rejoin, bRequireNavigation)
		|| FVector::DotProduct(Previous.Rejoin - Body.Base, Direction) <= DetourWaypointRadius)
	{
		return false;
	}
	Previous.AdvancePastReachedWaypoints(Body.Base);
	if (bTrimToCorner)
	{
		for (int32 Index = Previous.NextWaypoint; Index < Previous.Waypoints.Num(); ++Index)
		{
			if (FVector::DotProduct(Previous.Waypoints[Index] - Guess, Direction) > UE_KINDA_SMALL_NUMBER)
			{
				return false;
			}
		}
	}
	if (!CanContinueDetour(Previous, Context, Body, Monsters))
	{
		return false;
	}
	Detour = Previous;
	return true;
}

bool UASPlayerGroundPathFollowingComponent::CanContinueDetour(const FDetour& Candidate,
	const GroundNavigation::FContext& Context, const FBody& Body, const UASMassMonsterTargetQuerySubsystem* Monsters, double InputMagnitude) const
{
	const bool bRequireNavigation = !bDirectGroundMove;
	if (!CanStartDetourLeg(Context, Body, Candidate.GetTarget(), Monsters, bRequireNavigation, InputMagnitude))
	{
		return false;
	}
	for (int32 Index = Candidate.NextWaypoint; Index < Candidate.Waypoints.Num(); ++Index)
	{
		const FVector& End = Candidate.Waypoints.IsValidIndex(Index + 1) ? Candidate.Waypoints[Index + 1] : Candidate.Rejoin;
		if (!CanTraverseDetourLeg(Context, Body, Candidate.Waypoints[Index], End, Monsters, bRequireNavigation))
		{
			return false;
		}
	}
	return true;
}

TOptional<UASPlayerGroundPathFollowingComponent::FDetour> UASPlayerGroundPathFollowingComponent::FindTwoWaypointDetour(
	const GroundNavigation::FContext& Context, const FBody& Body, const UASMassMonsterTargetQuerySubsystem* Monsters,
	const FVector& Rejoin, float StepHeight, int32 PreferredSide, double InputMagnitude) const
{
	const FVector Delta = Rejoin - Body.Base;
	const FVector Forward = Delta.GetSafeNormal2D();
	const double Distance = Delta.Size2D();
	if (Distance <= 2.0 * DetourWaypointRadius)
	{
		return {};
	}

	const bool bRequireNavigation = !bDirectGroundMove;
	const bool bRejoiningAtGoal = IsFinalGroundSegment()
		&& FVector::DistSquared2D(Rejoin, GroundDestination.Location) <= FMath::Square(DetourProjectionExtent);
	const double ExitExtension = bRejoiningAtGoal ? Body.Radius * DetourExitExtensionInRadii : 0.0;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const int32 FirstSide = PreferredSide != 0 ? PreferredSide : -1;
	// Search short rows down either side of the blocker. The first point reaches the side,
	// the second passes the blocker before the character turns back toward the same segment.
	for (const int32 Side : {FirstSide, -FirstSide})
	{
		for (const double WidthInRadii : {3.1, 2.4, 4.3, 5.5})
		{
			struct FSample
			{
				FVector Feet;
				double Progress;
				TOptional<bool> CanRejoin;
			};
			const FVector SideOffset = Right * (Body.Radius * WidthInRadii * Side);
			const auto PointOnRow = [&](double Fraction) { return Body.Base + Delta * Fraction + SideOffset; };
			TArray<FSample, TInlineAllocator<8>> Samples;
			double LastSupportedFraction = 0.0;
			bool bRefinedExit = false;
			for (const double Fraction : {0.16, 0.26, 0.35, 0.55, 0.77, 0.90, 1.0})
			{
				const FVector Guess = PointOnRow(Fraction);
				FVector Feet;
				if (FindDetourFeet(Context, Guess, StepHeight, Feet, bRequireNavigation))
				{
					const double Progress = FVector::DotProduct(Feet - Body.Base, Forward);
					if (Progress > 0.0 && Progress <= Distance + DetourProjectionExtent)
					{
						Samples.Add({Feet, Progress, {}});
						LastSupportedFraction = Fraction;
					}
					continue;
				}
				if (Context.DebugClickId && GroundNavigation::IsDiagnosticsEnabled())
				{
					UE_LOG(LogASGroundMoveNavigation, VeryVerbose, TEXT("GroundMove click=%u event=detour_floor_rejected guess=%s"),
						Context.DebugClickId, *Guess.ToCompactString());
				}
				// A coarse sample can land just outside the standing space at the exit of a usable row.
				// Refine the interval beside that boundary before trying the other side.
				if (!bRefinedExit && LastSupportedFraction >= 0.55)
				{
					bRefinedExit = true;
					double Supported = LastSupportedFraction;
					double Unsupported = Fraction;
					FVector LastSupportedFeet = Samples.Last().Feet;
					for (int32 Step = 0; Step < DetourExitRefinementSteps; ++Step)
					{
						const double Mid = (Supported + Unsupported) * 0.5;
						if (FindDetourFeet(Context, PointOnRow(Mid), StepHeight, Feet, bRequireNavigation))
						{
							Supported = Mid;
							LastSupportedFeet = Feet;
						}
						else
						{
							Unsupported = Mid;
						}
					}
					const double Progress = FVector::DotProduct(LastSupportedFeet - Body.Base, Forward);
					if (Progress > Samples.Last().Progress + 1.0 && Progress <= Distance + DetourProjectionExtent)
					{
						Samples.Add({LastSupportedFeet, Progress, {}});
					}
				}
			}
			TOptional<FSample> FarExit;
			bool bFarExitTested = false;
			auto CanUseExit = [&](const FSample& Entry, FSample& Exit)
			{
				if (Exit.Progress - Entry.Progress < 2.0 * DetourWaypointRadius) return false;
				if (!Exit.CanRejoin.IsSet())
				{
					Exit.CanRejoin = CanTraverseDetourLeg(Context, Body, Exit.Feet, Rejoin, Monsters, bRequireNavigation);
				}
				return *Exit.CanRejoin && CanTraverseDetourLeg(Context, Body, Entry.Feet, Exit.Feet, Monsters, bRequireNavigation);
			};
			for (const FSample& Entry : Samples)
			{
				if (!CanStartDetourLeg(Context, Body, Entry.Feet, Monsters, bRequireNavigation, InputMagnitude))
				{
					continue;
				}
				for (int32 ExitIndex = Samples.Num() - 1; ExitIndex >= 0; --ExitIndex)
				{
					FSample& Exit = Samples[ExitIndex];
					if (CanUseExit(Entry, Exit))
					{
						return FDetour{{Entry.Feet, Exit.Feet}, Rejoin, Side};
					}
				}
				// A body beside the final goal can block a straight return from this row. A short
				// extension can clear it while still returning to the exact same rejoin point.
				if (ExitExtension > 0.0 && !bFarExitTested)
				{
					bFarExitTested = true;
					const FVector Guess = Rejoin + Forward * ExitExtension + Right * (Body.Radius * WidthInRadii * Side);
					FVector Feet;
					if (FindDetourFeet(Context, Guess, StepHeight, Feet, bRequireNavigation))
					{
						FarExit = FSample{Feet, FVector::DotProduct(Feet - Body.Base, Forward), {}};
					}
				}
				if (FarExit.IsSet() && CanUseExit(Entry, *FarExit))
				{
					return FDetour{{Entry.Feet, FarExit->Feet}, Rejoin, Side};
				}
			}
		}
	}
	return {};
}

void UASPlayerGroundPathFollowingComponent::EvaluateGroundMove(const GroundNavigation::FContext& Context,
	const UCharacterMovementComponent& Movement, const UASMassMonsterTargetQuerySubsystem* Monsters,
	double InputMagnitude, double Now)
{
	const FVector Feet = Context.FeetLocation;
	const FVector SegmentTarget = GetCurrentTargetLocation();
	const FVector ToTarget = SegmentTarget - Feet;
	const double TargetDistance = ToTarget.Size2D();
	const UCapsuleComponent& Capsule = *Context.Capsule;
	const FBody Body{Feet, Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight() * 2.0f};
	const double Speed = FMath::Max(Movement.Velocity.Size2D(), Movement.GetMaxSpeed() * InputMagnitude);
	const double ProbeDistance = FMath::Max(Body.Radius, Speed * LookAheadSeconds);
	const bool bFinal = IsFinalGroundSegment();
	const bool bRequireNavigation = !bDirectGroundMove;

	if (bFinal && TargetDistance <= NearContactDistance)
	{
		// The ordinary arrival check runs before the move input. A still-active request at
		// the endpoint is on the wrong surface or has a blocked final approach.
		if (BlockedSince < 0.0 && Context.DebugClickId)
		{
			GroundNavigation::LogTerminalArrivalProbe(Context, GroundDestination, bDirectGroundMove,
				!bDirectGroundMove && Super::HasReachedDestination(Feet));
		}
		Detour.Reset();
		SetGroundBlocked(true, Now, TEXT("terminal_arrival_failed"));
		return;
	}

	if (bFinal && TargetDistance <= ProbeDistance)
	{
		FVector StandingFeet = GroundDestination.Location;
		const bool bHasStandingSpace = GroundNavigation::FindStandingFeet(Context, GroundDestination.Location, StandingFeet, false);
		const FVector ToGoal = StandingFeet - Feet;
		const FBody BodyAtGoal{StandingFeet, Body.Radius, Body.Height};
		const bool bMassOccupied = Monsters && Monsters->IsBodyOccupied(BodyAtGoal);
		const bool bWorldOccupied = !bHasStandingSpace || !GroundNavigation::HasClearCapsule(Context, StandingFeet, true);
		if (bMassOccupied || bWorldOccupied)
		{
			// All physical bodies can halt a terminal approach at contact. Only visible bodies
			// can trigger steering. Avoid using hidden occupancy as long-range guidance.
			const double SmallStepFraction = FMath::Min(1.0, NearContactDistance / FMath::Max(TargetDistance, 1.0));
			const FVector SmallStep = ToTarget * SmallStepFraction;
			double Time = 1.0;
			FVector Normal;
			const bool bNearGoal = ToGoal.SizeSquared2D() <= FMath::Square(GroundNavigation::AcceptanceRadius)
				&& FMath::Abs(ToGoal.Z) <= Movement.MaxStepHeight;
			const bool bMassContact = bMassOccupied && Monsters->FindBodyContact(Body, SmallStep, Time, Normal);
			const bool bWorldContact = bWorldOccupied
				&& !GroundNavigation::HasClearGroundSegment(Context, Feet, Feet + SmallStep, true, bRequireNavigation);
			if (bNearGoal || bMassContact || bWorldContact)
			{
				Detour.Reset();
				SetGroundBlocked(true, Now, bMassOccupied ? TEXT("goal_mass_occupied") : TEXT("goal_world_occupied"));
				return;
			}
		}
	}

	const double LookAhead = FMath::Min(ProbeDistance, TargetDistance);
	const FVector Forward = ToTarget.GetSafeNormal2D();
	const double WorldLookAhead = FMath::Min(LookAhead, WallProbeDistance);
	// A safe standing point can still be reached along a path that grazes a physical wall.
	FHitResult WallHit;
	const bool bCaptureWallHit = GroundDebugClickId && Now >= NextDebugWallTime && GroundNavigation::IsDiagnosticsEnabled();
	bool bWorldWallAhead = GroundNavigation::HasGroundWallAhead(Context, Forward, WorldLookAhead,
		bCaptureWallHit ? &WallHit : nullptr);
	if (bWorldWallAhead && bCaptureWallHit)
	{
		LogForwardWallHit(WallHit, Now);
	}
	if (bWorldWallAhead && bRequireNavigation && !bFinal && TargetDistance > UE_SMALL_NUMBER
		&& GroundNavigation::HasClearGroundSegment(Context, Feet, Feet + ToTarget * (WorldLookAhead / TargetDistance), true))
	{
		// A level probe or the step-up lift can hit overhead geometry even when the grounded leg fits.
		bWorldWallAhead = false;
		if (bCaptureWallHit)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("GroundMove click=%u request=%u event=forward_wall_ground_clear waypoint=%d"),
				GroundDebugClickId, GroundRequestId.GetID(), MoveSegmentEndIndex);
		}
	}
	double ForwardContactTime = 1.0;
	FVector ForwardContactNormal;
	const bool bMonsterAhead = Monsters && LookAhead > UE_SMALL_NUMBER
		&& Monsters->FindVisibleBodyContact(Body, ToTarget * (LookAhead / TargetDistance),
			ForwardContactTime, ForwardContactNormal);
	// A short clear probe can occur while still beside the blocker. Finish a valid
	// rejoin instead of turning back into the blocker from that position.
	if (Detour.IsSet() && CanContinueDetour(*Detour, Context, Body, Monsters, InputMagnitude))
	{
		SetGroundBlocked(false, Now);
		return;
	}
	if (!bMonsterAhead)
	{
		Detour.Reset();
		SetGroundBlocked(bWorldWallAhead, Now, TEXT("world_path_blocked"));
		return;
	}

	const int32 PreferredSide = Detour.IsSet() ? Detour->Side : 0;
	Detour.Reset();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector SegmentStart = *Path->GetPathPointLocation(MoveSegmentStartIndex);
	const FVector SegmentDelta = SegmentTarget - SegmentStart;
	const double SegmentLength = SegmentDelta.Size2D();
	const double AlongSegment = FVector::DotProduct(Feet - SegmentStart, SegmentDelta.GetSafeNormal2D());
	const double RejoinAdvance = LookAhead + FMath::Max(Body.Radius * 7.0, LookAhead * 1.5);
	const double RejoinFraction = FMath::Clamp((AlongSegment + RejoinAdvance) / FMath::Max(SegmentLength, 1.0), 0.0, 1.0);
	const FVector RejoinGuess = SegmentStart + SegmentDelta * RejoinFraction;
	FVector Rejoin;
	if (!FindDetourFeet(Context, RejoinGuess, Movement.MaxStepHeight, Rejoin, bRequireNavigation))
	{
		SetGroundBlocked(true, Now, TEXT("detour_rejoin_unavailable"));
		return;
	}

	double BestScore = -TNumericLimits<double>::Max();
	const double ContactDistance = LookAhead * ForwardContactTime;
	for (const int32 Side : {-1, 1})
	{
		for (int32 CandidateIndex = 0; CandidateIndex < 2; ++CandidateIndex)
		{
			// Peek alongside the blocker, then converge beyond it within this path segment.
			const double Advance = FMath::Min(TargetDistance,
				ContactDistance + Body.Radius * (CandidateIndex == 0 ? 1.7 : 2.3));
			const double Offset = Body.Radius * (CandidateIndex == 0 ? 2.8 : 4.3);
			const FVector Guess = Feet + ToTarget * (Advance / TargetDistance) + Right * (Side * Offset);
			FVector Waypoint;
			if (!FindDetourFeet(Context, Guess, Movement.MaxStepHeight, Waypoint, bRequireNavigation)
				|| !CanStartDetourLeg(Context, Body, Waypoint, Monsters, bRequireNavigation, InputMagnitude)
				|| !CanTraverseDetourLeg(Context, Body, Waypoint, Rejoin, Monsters, bRequireNavigation))
			{
				continue;
			}
			const FVector Delta = Waypoint - Feet;
			const double Progress = FVector::DotProduct(Delta, Forward);
			const double LateralDistance = FMath::Abs(FVector::DotProduct(Delta, Right));
			const double Score = Progress - LateralDistance * 0.5 + (Side == PreferredSide ? Body.Radius : 0.0);
			if (Progress >= UE_SMALL_NUMBER && Score > BestScore)
			{
				BestScore = Score;
				Detour = FDetour{{Waypoint}, Rejoin, Side};
			}
		}
	}
	if (!Detour.IsSet() && (PreferredSide != 0 || Now >= NextTwoWaypointCheck
		|| (BlockedSince >= 0.0 && Now - BlockedSince >= MaxBlockedSeconds)))
	{
		NextTwoWaypointCheck = Now + TwoWaypointCheckInterval;
		// The forward contact normal points out of the blocker. Try the side away from it
		// before narrower routes that would turn into its approach.
		const double LateralNormal = FVector::DotProduct(ForwardContactNormal, Right);
		const int32 AwaySide = FMath::Abs(LateralNormal) >= 0.25 ? (LateralNormal > 0.0 ? 1 : -1) : 0;
		const int32 SearchSide = PreferredSide != 0 ? PreferredSide : AwaySide;
		Detour = FindTwoWaypointDetour(Context, Body, Monsters, Rejoin, Movement.MaxStepHeight, SearchSide, InputMagnitude);
		if (Detour.IsSet() && GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("GroundMove click=%u request=%u event=two_waypoint_detour entry=%s exit=%s rejoin=%s"),
				GroundDebugClickId, GroundRequestId.GetID(), *Detour->Waypoints[0].ToCompactString(),
				*Detour->Waypoints[1].ToCompactString(), *Rejoin.ToCompactString());
		}
	}
	SetGroundBlocked(!Detour.IsSet(), Now, TEXT("no_mass_detour"));
}

void UASPlayerGroundPathFollowingComponent::SetGroundBlocked(bool bBlocked, double Now, const TCHAR* Reason)
{
	if (bBlocked && BlockedSince < 0.0)
	{
		BlockedSince = Now;
		ResetBlockDetectionData();
		if (GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("GroundMove click=%u request=%u event=waiting reason=%s"),
				GroundDebugClickId, GroundRequestId.GetID(), Reason);
		}
	}
	else if (!bBlocked)
	{
		if (BlockedSince >= 0.0 && GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("GroundMove click=%u request=%u event=resumed waited=%.3f"),
				GroundDebugClickId, GroundRequestId.GetID(), Now - BlockedSince);
		}
		BlockedSince = -1.0;
	}
}

bool UASPlayerGroundPathFollowingComponent::ShouldLogGroundProgress(double Now)
{
	if (!GroundDebugClickId || Now < NextDebugSampleTime || !GroundNavigation::IsDiagnosticsEnabled())
	{
		return false;
	}
	NextDebugSampleTime = Now + DebugSampleInterval;
	return true;
}

void UASPlayerGroundPathFollowingComponent::LogGroundProgress(const UCharacterMovementComponent* Movement,
	const TCHAR* State, const FVector& OriginalInput, const FVector& MoveInput, bool bDispatch) const
{
	const TCHAR* Dispatch = TEXT("none");
	if (bDispatch && NavMovementInterface.IsValid())
	{
		Dispatch = NavMovementInterface->UseAccelerationForPathFollowing() ? TEXT("RequestPathMove") : TEXT("RequestDirectMove");
	}
	const FVector Feet = Movement ? Movement->GetFeetLocation() : FVector::ZeroVector;
	const FVector Velocity = Movement ? Movement->Velocity : FVector::ZeroVector;
	const FVector Acceleration = Movement ? Movement->GetCurrentAcceleration() : FVector::ZeroVector;
	const FVector Target = GetCurrentTargetLocation();
	const double Now = GetWorld()->GetTimeSeconds();
	UE_LOG(LogASGroundMoveNavigation, Log,
		TEXT("GroundMove click=%u request=%u event=following mode=%s state=%s status=%s dispatch=%s elapsed=%.3f "
			"segment=%d:%d nodes=%llu:%llu feet=%s target=%s remaining_2d=%.1f velocity=%s acceleration=%s "
			"input_before=%s input_after=%s movement_mode=%d input_ignored=%d root_motion=%d nav_link=%d wait=%.3f detour=%d"),
		GroundDebugClickId, GroundRequestId.GetID(), bDirectGroundMove ? TEXT("direct") : TEXT("nav"), State,
		*GetStatusDesc(), Dispatch, Now - GroundDebugStartTime, MoveSegmentStartIndex, MoveSegmentEndIndex,
		static_cast<uint64>(MoveSegmentStartRef), static_cast<uint64>(MoveSegmentEndRef),
		*Feet.ToCompactString(), *Target.ToCompactString(), FVector::Dist2D(Feet, GroundDestination.Location),
		*Velocity.ToCompactString(), *Acceleration.ToCompactString(),
		*OriginalInput.ToCompactString(), *MoveInput.ToCompactString(),
		Movement ? static_cast<int32>(Movement->MovementMode.GetValue()) : -1,
		Movement && Movement->IsMoveInputIgnored(), Movement && (Movement->HasAnimRootMotion() || Movement->HasRootMotionSources()),
		HasStartedNavLinkMove() || IsCurrentSegmentNavigationLink(),
		BlockedSince >= 0.0 ? Now - BlockedSince : 0.0, Detour.IsSet());
}

void UASPlayerGroundPathFollowingComponent::LogForwardWallHit(const FHitResult& Hit, double Now)
{
	if (Now < NextDebugWallTime)
	{
		return;
	}
	NextDebugWallTime = Now + DebugSampleInterval;
	UE_LOG(LogASGroundMoveNavigation, Log,
		TEXT("GroundMove click=%u request=%u event=forward_wall mode=%s actor=%s component=%s "
			"impact=%s normal=%s sweep_start=%s sweep_end=%s hit_time=%.3f penetrating=%d"),
		GroundDebugClickId, GroundRequestId.GetID(), bDirectGroundMove ? TEXT("direct") : TEXT("nav"),
		*GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), *Hit.ImpactPoint.ToCompactString(),
		*Hit.ImpactNormal.ToCompactString(), *Hit.TraceStart.ToCompactString(), *Hit.TraceEnd.ToCompactString(),
		Hit.Time, Hit.bStartPenetrating);
}

void UASPlayerGroundPathFollowingComponent::QueueBlockedFinish()
{
	DeferredFinish = {GroundRequestId, GroundMoveGeneration};
	if (GroundDebugClickId && GroundNavigation::IsDiagnosticsEnabled())
	{
		const TCHAR* Reason = BlockedSince >= 0.0 ? TEXT("blocked_wait_expired") : TEXT("direct_no_progress");
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("GroundMove click=%u request=%u event=finish_queued reason=%s"),
			GroundDebugClickId, GroundRequestId.GetID(), Reason);
	}
}

void UASPlayerGroundPathFollowingComponent::TickGroundMove()
{
	if (GroundDebugClickId && HasActiveGroundMove() && (GetStatus() != EPathFollowingStatus::Moving
		|| !Path.IsValid() || !Path->IsValid()) && ShouldLogGroundProgress(GetWorld()->GetTimeSeconds()))
	{
		const ACharacter* Character = GroundCharacter.Get();
		const TCHAR* State = Path.IsValid() && Path->IsWaitingForRepath() ? TEXT("pending_repath") : TEXT("not_dispatching");
		LogGroundProgress(Character ? Character->GetCharacterMovement() : nullptr, State,
			FVector::ZeroVector, FVector::ZeroVector, false);
	}
	if (!DeferredFinish.RequestId.IsValid())
	{
		return;
	}
	const FDeferredFinish Finish = DeferredFinish;
	DeferredFinish = {};
	if (!HasActiveGroundMove() || Finish.RequestId != GroundRequestId || Finish.Generation != GroundMoveGeneration)
	{
		return;
	}
	const ACharacter* Character = GroundCharacter.Get();
	if (!CanSteer(Character ? Character->GetCharacterMovement() : nullptr))
	{
		ClearSteering();
		return;
	}
	OnPathFinished(EPathFollowingResult::Blocked, FPathFollowingResultFlags::None);
}

void UASPlayerGroundPathFollowingComponent::ClearSteering()
{
	if (const ACharacter* Character = GroundCharacter.Get())
	{
		if (auto* Movement = Cast<UASCharacterMovementComponent>(Character->GetCharacterMovement()))
		{
			Movement->SetGroundPathSteering(false);
		}
	}
	Detour.Reset();
	NextForwardCheck = 0.0;
	NextTwoWaypointCheck = 0.0;
	BlockedSince = -1.0;
}

void UASPlayerGroundPathFollowingComponent::ClearGroundMove()
{
	ClearSteering();
	GroundRequestId = FAIRequestID::InvalidRequest;
	GroundDebugClickId = 0;
	GroundDebugStartTime = 0.0;
	NextDebugSampleTime = 0.0;
	NextDebugWallTime = 0.0;
	GroundCharacter.Reset();
	GroundDestination = FNavLocation();
	DeferredFinish = {};
	bDirectGroundMove = false;
	DirectBestDistance = 0.0;
	DirectLastProgressTime = 0.0;
}
