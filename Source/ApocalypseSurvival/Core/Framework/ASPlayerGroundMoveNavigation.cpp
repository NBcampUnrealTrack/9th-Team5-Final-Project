#include "Core/Framework/ASPlayerGroundMoveNavigation.h"

#include "Algo/Reverse.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshPath.h"
#include "NavMesh/RecastNavMesh.h"

DEFINE_LOG_CATEGORY(LogASGroundMoveNavigation);

namespace ASPlayerGroundMoveNavigation
{
namespace
{
	constexpr float SurfaceHalfHeight = 45.0f;
	constexpr float WideHalfHeight = 20000.0f;
	constexpr float GroundProbeHalfHeight = 32.0f;
	constexpr float GroundSweepLead = 6.0f;
	constexpr double InitialContactDistance = 0.1;
	constexpr float SegmentProjectionRadius = 5.0f;
	constexpr float EndpointRadius = 2.0f;
	constexpr float EndpointHeightTolerance = 10.0f;
	constexpr int32 MaxPathChecks = 6;
	constexpr int32 MaxForwardPathChecks = 3;
	constexpr int32 MaxDeparturePathChecks = 3;
	constexpr int32 MaxTravelSamples = 192;
	constexpr int32 MaxCorridorTravelSamples = 4096;
	constexpr int32 MaxObstacleRouteAttempts = 2;
	constexpr double ObstacleRouteRange = 1400.0;
	constexpr double ObstacleRoutePadding = 16.0;
	constexpr double TravelSampleSpacing = 100.0;
	constexpr double DirectSampleSpacing = 25.0;
	constexpr int32 MaxDirectObstacleSamples = 512;
	constexpr double DirectGoalCorrection = 224.0;
	constexpr int32 MaxDirectGoalRoutes = 4;
	constexpr float DepartureProjectionRadius = 12.0f;
	constexpr int32 MaxCandidateChecks = 120;
	constexpr int32 MaxPolysToSample = 16;
	constexpr double MaxForwardDistance = 6400.0;
	constexpr float NarrowSearchRadii[] = {50.0f, 150.0f, 400.0f};
	constexpr float WideSearchRadii[] = {800.0f, 1600.0f, 3200.0f, 6400.0f};

#if !UE_BUILD_SHIPPING
	TAutoConsoleVariable<int32> CVarGroundMoveDebug(
		TEXT("as.GroundMove.Debug"), 1,
		TEXT("Log click movement input, path search and movement outcomes (0 disables)."), ECVF_Default);
#endif

	bool IsWithin(const FVector& Point, const FVector& Origin, const float Radius, const float HalfHeight)
	{
		return FVector::DistSquared2D(Point, Origin) <= FMath::Square(Radius)
			&& FMath::Abs(Point.Z - Origin.Z) <= HalfHeight;
	}

	enum class ESearchRejection : uint8
	{
		None,
		NoProgress,
		Duplicate,
		NoFloor,
		UnwalkableFloor,
		CapsuleOverlap,
		AlreadyHere,
		NoEndNode,
		CachedUnreachable,
		PartialPath,
		NodeLimit,
		StartOffNav,
		EndOffNav,
		QueryFailed,
		InvalidPath,
		WrongNavData,
		StartMismatch,
		EndMismatch,
		WrongEndSurface,
		DepartureBlocked,
		TravelBlocked,
		TravelBudget,
		Count,
	};
	constexpr int32 SearchRejectionCount = static_cast<int32>(ESearchRejection::Count);
	constexpr const TCHAR* SearchRejectionNames[] = {
		TEXT("none"), TEXT("no_progress"), TEXT("duplicate"), TEXT("no_floor"), TEXT("unwalkable_floor"),
		TEXT("capsule_overlap"), TEXT("already_here"), TEXT("no_end_node"), TEXT("cached_unreachable"),
		TEXT("partial_path"), TEXT("node_limit"), TEXT("start_off_nav"), TEXT("end_off_nav"), TEXT("query_failed"),
		TEXT("invalid_path"), TEXT("wrong_nav_data"), TEXT("start_mismatch"), TEXT("end_mismatch"),
		TEXT("wrong_end_surface"), TEXT("departure_blocked"), TEXT("travel_blocked"), TEXT("travel_budget"),
	};
	static_assert(UE_ARRAY_COUNT(SearchRejectionNames) == SearchRejectionCount);

	struct FCandidateRejection
	{
		ESearchRejection Reason = ESearchRejection::None;
		const AActor* Actor = nullptr;
		const UPrimitiveComponent* Component = nullptr;
		FVector Normal = FVector::ZeroVector;
		int32 WaypointIndex = INDEX_NONE;
	};

	struct FGroundCollision
	{
		FGroundCollision(const FContext& InContext, const bool bIncludePawns)
			: Context(InContext)
			, Params(SCENE_QUERY_STAT(ASPlayerGroundMove), false, &Context.Character)
			, ObjectType(Context.Capsule->GetCollisionObjectType())
			, Rotation(Context.Capsule->GetComponentQuat())
			, Radius(FMath::Min(Context.Capsule->GetScaledCapsuleRadius(),
				Context.Capsule->GetScaledCapsuleHalfHeight()))
			, HalfHeight(Context.Capsule->GetScaledCapsuleHalfHeight())
			, Shape(FCollisionShape::MakeCapsule(Radius, HalfHeight))
		{
			Context.Capsule->InitSweepCollisionParams(Params, Response);
			GroundResponse = Response;
			GroundResponse.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
			if (!bIncludePawns)
			{
				Response = GroundResponse;
			}
		}

		bool FindStandingFeet(const FVector& Feet, FVector& OutStandingFeet,
			FCandidateRejection* OutRejection = nullptr, bool bIdentifyOverlapBlocker = false, FHitResult* OutFloor = nullptr) const
		{
			const FVector FloorProbe(0.0, 0.0, GroundProbeHalfHeight);
			FHitResult Floor;
			const bool bHitFloor = Context.World->LineTraceSingleByChannel(Floor, Feet + FloorProbe, Feet - FloorProbe,
				ObjectType, Params, GroundResponse);
			if (!bHitFloor || !Context.Movement->IsWalkable(Floor) || Floor.ImpactNormal.Z <= UE_SMALL_NUMBER)
			{
				if (OutRejection)
				{
					*OutRejection = {bHitFloor ? ESearchRejection::UnwalkableFloor : ESearchRejection::NoFloor,
						Floor.GetActor(), Floor.GetComponent()};
				}
				return false;
			}

			// Raise the full capsule off the floor by the same gap that CharacterMovement maintains.
			// On a slope its round end touches uphill of the vertical line through the capsule center.
			const double FloorGap = (UCharacterMovementComponent::MIN_FLOOR_DIST
				+ UCharacterMovementComponent::MAX_FLOOR_DIST) * 0.5;
			const double SlopeLift = Radius * (1.0 / Floor.ImpactNormal.Z - 1.0);
			FVector Center(Feet.X, Feet.Y, Floor.ImpactPoint.Z + HalfHeight + SlopeLift + FloorGap);
			const FVector SweepLead(0.0, 0.0, GroundSweepLead);
			FHitResult Support;
			if (Context.World->SweepSingleByChannel(Support, Center + SweepLead,
				Center - SweepLead, Rotation, ObjectType, Shape, Params, GroundResponse)
				&& !Support.bStartPenetrating && Context.Movement->IsWalkable(Support))
			{
				Center.Z = Support.Location.Z + FloorGap;
			}

			if (Context.World->OverlapBlockingTestByChannel(Center, Rotation, ObjectType, Shape, Params, Response))
			{
				if (OutRejection)
				{
					OutRejection->Reason = ESearchRejection::CapsuleOverlap;
					if (bIdentifyOverlapBlocker)
					{
						TArray<FOverlapResult> Overlaps;
						Context.World->OverlapMultiByChannel(Overlaps, Center, Rotation, ObjectType, Shape, Params, Response);
						for (const FOverlapResult& Overlap : Overlaps)
						{
							if (!Overlap.bBlockingHit) continue;
							OutRejection->Actor = Overlap.GetActor();
							OutRejection->Component = Overlap.GetComponent();
							break;
						}
					}
				}
				return false;
			}
			OutStandingFeet = Center - FVector(0.0, 0.0, HalfHeight);
			if (OutFloor) *OutFloor = Floor;
			return true;
		}

		bool SweepBetween(const FVector& StartFeet, const FVector& EndFeet) const
		{
			const FVector Offset(0.0, 0.0, HalfHeight);
			FHitResult Hit;
			return !Context.World->SweepSingleByChannel(Hit, StartFeet + Offset, EndFeet + Offset,
				Rotation, ObjectType, Shape, Params, Response);
		}

		bool CanReachFromCurrentCapsule(const FVector& EndFeet) const
		{
			FVector StandingFeet;
			if (!FindStandingFeet(EndFeet, StandingFeet))
			{
				return false;
			}
			const FVector Center = Context.Capsule->GetComponentLocation();
			const FVector End = StandingFeet + FVector(0.0, 0.0, HalfHeight);
			return !HasWallBetween(Center, End, Context.FeetLocation.Z);
		}

		bool HasWallAhead(const FVector& Direction, const double Distance, FHitResult* OutWallHit) const
		{
			const FVector Forward = Direction.GetSafeNormal2D();
			if (Forward.IsNearlyZero() || Distance <= 0.0)
			{
				return false;
			}
			const FVector Center = Context.Capsule->GetComponentLocation();
			return HasWallBetween(Center, Center + Forward * Distance, Context.FeetLocation.Z, OutWallHit);
		}

		bool HasWallBetween(const FVector& Center, const FVector& End, const double FeetZ, FHitResult* OutWallHit = nullptr) const
		{
			FHitResult Hit;
			if (!Context.World->SweepSingleByChannel(Hit, Center, End, Rotation, ObjectType, Shape, Params, Response))
			{
				return false;
			}
			FCollisionQueryParams SweepParams = Params;
			SweepParams.bFindInitialOverlaps = false;
			const FVector Direction = (End - Center).GetSafeNormal();
			const auto IsLeavingContact = [&Direction](const FHitResult& Contact)
			{
				return (Contact.bStartPenetrating || Contact.Distance <= InitialContactDistance)
					&& !Contact.Normal.IsNearlyZero()
					&& FVector::DotProduct(Direction, Contact.Normal) >= 0.0;
			};
			if (IsLeavingContact(Hit))
			{
				// Check other initial contacts before suppressing outward contact, especially at corners.
				TArray<FHitResult> Contacts;
				Context.World->SweepMultiByChannel(Contacts, Center, End, Rotation, ObjectType, Shape, Params, Response);
				const FHitResult* BlockingContact = Contacts.FindByPredicate([&](const FHitResult& Contact)
				{
					return Contact.bBlockingHit && !IsLeavingContact(Contact);
				});
				if (BlockingContact)
				{
					Hit = *BlockingContact;
				}
				else if (!Context.World->SweepSingleByChannel(Hit, Center, End, Rotation, ObjectType, Shape, SweepParams, Response)
					|| IsLeavingContact(Hit))
				{
					return false;
				}
			}
			if (Context.Movement->IsWalkable(Hit))
			{
				return false;
			}
			const double StepHeight = Context.Movement->MaxStepHeight;
			if (StepHeight <= 0.0 || Hit.ImpactPoint.Z > FeetZ + StepHeight
				|| !Context.Movement->CanStepUp(Hit))
			{
				if (OutWallHit) *OutWallHit = Hit;
				return true;
			}
			const FVector Raise(0.0, 0.0, StepHeight);
			FHitResult UpHit;
			const bool bHitAbove = Context.World->SweepSingleByChannel(UpHit, Center, Center + Raise,
				Rotation, ObjectType, Shape, SweepParams, Response);
			if (bHitAbove && UpHit.bStartPenetrating)
			{
				if (OutWallHit) *OutWallHit = UpHit;
				return true;
			}
			// CharacterMovement still tries the forward step when the lift stops at a ceiling.
			// The sweep location is the capsule center. Leave a small gap before sweeping forward.
			const double ReachedHeight = bHitAbove
				? FMath::Clamp(UpHit.Location.Z - Center.Z - InitialContactDistance, 0.0, StepHeight)
				: StepHeight;
			const FVector ReachedRaise(0.0, 0.0, ReachedHeight);
			const bool bStepBlocked = Context.World->SweepSingleByChannel(Hit, Center + ReachedRaise, End + ReachedRaise,
				Rotation, ObjectType, Shape, SweepParams, Response);
			if (bStepBlocked && OutWallHit) *OutWallHit = Hit;
			return bStepBlocked;
		}

		const FContext& Context;
		FCollisionQueryParams Params;
		FCollisionResponseParams Response;
		FCollisionResponseParams GroundResponse;
		const ECollisionChannel ObjectType;
		const FQuat Rotation;
		const float Radius;
		const float HalfHeight;
		const FCollisionShape Shape;
	};

	bool IsGroundNavSegmentClear(const FContext& Context, const FNavLocation& Start, const FNavLocation& End)
	{
		FVector HitLocation;
		FNavigationRaycastAdditionalResults Raycast;
		bool bObstructed;
#if WITH_RECAST
		if (Cast<ARecastNavMesh>(Context.NavData))
		{
			// Both projected endpoints are inside one convex polygon. A ray ending on its edge
			// can report a different containing polygon. The caller still checks the actual capsule sweep.
			if (Start.NodeRef != INVALID_NAVNODEREF && Start.NodeRef == End.NodeRef)
			{
				return true;
			}
			bObstructed = ARecastNavMesh::NavMeshRaycast(Context.NavData, Start.NodeRef, Start.Location,
				End.Location, HitLocation, &Raycast, Context.Filter, &Context.QueryOwner);
		}
		else
#endif
		{
			bObstructed = Context.NavData->Raycast(Start.Location, End.Location, HitLocation,
				&Raycast, Context.Filter, &Context.QueryOwner);
		}
		return !bObstructed && Raycast.bIsRayEndInCorridor;
	}

	bool CheckGroundNavigation(const FContext& Context, const FVector& StartFeet, const FVector& EndFeet,
		FNavLocation& Start, FNavLocation& End)
	{
		return ProjectGround(Context, StartFeet, Start, SegmentProjectionRadius, SurfaceHalfHeight)
			&& ProjectGround(Context, EndFeet, End, SegmentProjectionRadius, SurfaceHalfHeight)
			&& IsGroundNavSegmentClear(Context, Start, End);
	}

	bool CheckWorldSegment(const FContext& Context, const FVector& StartFeet, const FVector& EndFeet,
		const bool bIncludePawns, FVector* OutEndStandingFeet)
	{
		// Sample support along the short segment, then sweep between the corresponding standing heights.
		// A flat sweep at the source height would hit ordinary uphill ramps.
		const FGroundCollision Collision(Context, bIncludePawns);
		FVector LastStandingFeet;
		if (!Collision.FindStandingFeet(StartFeet, LastStandingFeet))
		{
			return false;
		}
		const double Distance = FVector::Dist2D(StartFeet, EndFeet);
		const int32 NumSweeps = FMath::Clamp(FMath::CeilToInt(Distance / 30.0), 1, 12);
		for (int32 Index = 1; Index <= NumSweeps; ++Index)
		{
			const FVector Feet = FMath::Lerp(StartFeet, EndFeet, static_cast<double>(Index) / NumSweeps);
			FVector StandingFeet;
			if (!Collision.FindStandingFeet(Feet, StandingFeet)
				|| (!StandingFeet.Equals(LastStandingFeet, UE_KINDA_SMALL_NUMBER)
					&& !Collision.SweepBetween(LastStandingFeet, StandingFeet)))
			{
				return false;
			}
			LastStandingFeet = StandingFeet;
		}
		if (OutEndStandingFeet)
		{
			*OutEndStandingFeet = LastStandingFeet;
		}
		return true;
	}

	bool CheckGroundSegment(const FContext& Context, const FVector& StartFeet, const FVector& EndFeet,
		const bool bIncludePawns, FVector* OutEndStandingFeet = nullptr)
	{
		FNavLocation Start;
		FNavLocation End;
		if (!CheckGroundNavigation(Context, StartFeet, EndFeet, Start, End))
		{
			return false;
		}

		const FVector StartFloor(StartFeet.X, StartFeet.Y, Start.Location.Z);
		const FVector EndFloor(EndFeet.X, EndFeet.Y, End.Location.Z);
		return CheckWorldSegment(Context, StartFloor, EndFloor, bIncludePawns, OutEndStandingFeet);
	}

	bool CheckArrivalGeometry(const FContext& Context, const FNavLocation& Destination, FVector& OutStandingFeet)
	{
		return Context.IsValid() && Context.Movement->IsMovingOnGround()
			&& !Context.Movement->HasAnimRootMotion() && !Context.Movement->HasRootMotionSources()
			&& IsWithin(Context.FeetLocation, Destination.Location, AcceptanceRadius, SurfaceHalfHeight)
			&& CheckGroundSegment(Context, Context.FeetLocation, Destination.Location, true, &OutStandingFeet);
	}

	bool IsNavigationLink(const FNavPathPoint& Point)
	{
		return Point.CustomNavLinkId != FNavLinkId::Invalid || FNavMeshNodeFlags(Point.Flags).IsNavLink();
	}

	bool CheckTravelSegment(const FGroundCollision& Collision, const FVector& StartFeet, const FVector& End,
		const FVector& StartCenter, int32& RemainingSamples, FVector& OutFeet, FCandidateRejection& Rejection,
		double SampleSpacing = TravelSampleSpacing)
	{
		const double Distance = FVector::Dist2D(StartFeet, End);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Distance / SampleSpacing));
		const FVector Offset(0.0, 0.0, Collision.HalfHeight);
		FVector Center = StartCenter;
		OutFeet = StartFeet;
		for (int32 Step = 1; Step <= Steps; ++Step)
		{
			if (RemainingSamples == 0)
			{
				Rejection.Reason = ESearchRejection::TravelBudget;
				return false;
			}
			--RemainingSamples;
			const FVector Sample = FMath::Lerp(StartFeet, End, static_cast<double>(Step) / Steps);
			FVector StandingFeet = Sample;
			const bool bStanding = Collision.FindStandingFeet(Sample, StandingFeet, &Rejection, true);
			const FVector NextCenter = StandingFeet + Offset;
			FHitResult WallHit;
			if (Collision.HasWallBetween(Center, NextCenter, OutFeet.Z, &WallHit))
			{
				Rejection = {ESearchRejection::TravelBlocked, WallHit.GetActor(), WallHit.GetComponent(), WallHit.Normal};
				return false;
			}
			if (!bStanding) return false;
			OutFeet = StandingFeet;
			Center = NextCenter;
		}
		return true;
	}

	FCandidateRejection ValidateTravel(const FContext& Context, const FNavigationPath& Path, int32& RemainingSamples)
	{
		const TArray<FNavPathPoint>& Points = Path.GetPathPoints();
		const FGroundCollision Collision(Context, false);
		const FVector Offset(0.0, 0.0, Collision.HalfHeight);
		FVector Feet = Context.FeetLocation;
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			const FVector End = *Path.GetPathPointLocation(Index);
			FVector EndFeet;
			FCandidateRejection Rejection;
			// The link controls travel between its entry and exit. The next walking leg starts at its exit.
			const bool bLink = IsNavigationLink(Points[Index - 1]);
			const FVector StartCenter = Index == 1 ? Context.Capsule->GetComponentLocation() : Feet + Offset;
			const bool bClear = bLink ? Collision.FindStandingFeet(End, EndFeet, &Rejection, true)
				: CheckTravelSegment(Collision, Feet, End, StartCenter, RemainingSamples, EndFeet, Rejection);
			if (!bClear)
			{
				if (Rejection.Reason != ESearchRejection::TravelBudget)
				{
					Rejection.Reason = Index == 1 ? ESearchRejection::DepartureBlocked : ESearchRejection::TravelBlocked;
				}
				Rejection.WaypointIndex = Index;
				return Rejection;
			}
			Feet = EndFeet;
		}
		return {};
	}

	ESearchRejection ValidateNavigation(const FContext& Context, const FNavPathSharedPtr& Path, const FNavLocation& Destination)
	{
		if (!Context.IsValid() || !Path.IsValid() || !Path->IsValid() || Path->IsPartial())
		{
			return ESearchRejection::InvalidPath;
		}
		if (Path->GetNavigationDataUsed() != Context.NavData)
		{
			return ESearchRejection::WrongNavData;
		}
		if (!IsWithin(Path->GetEndLocation(), Destination.Location, EndpointRadius, EndpointHeightTolerance))
		{
			return ESearchRejection::EndMismatch;
		}
		if (!IsWithin(Path->GetStartLocation(), Context.FeetLocation,
			Context.Capsule->GetScaledCapsuleRadius(), SurfaceHalfHeight))
		{
			return ESearchRejection::StartMismatch;
		}
#if WITH_RECAST
		const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData);
		const FNavMeshPath* MeshPath = Path->CastPath<FNavMeshPath>();
		if (Recast && MeshPath && !MeshPath->PathCorridor.IsEmpty())
		{
			// The tile can have been rebuilt since the click. Check the actual terminal polygon.
			FVector EndOnPoly;
			const bool bMatchesSurface = Recast->GetClosestPointOnPoly(MeshPath->PathCorridor.Last(), Destination.Location, EndOnPoly)
				&& IsWithin(EndOnPoly, Destination.Location, EndpointRadius, EndpointHeightTolerance);
			return bMatchesSurface ? ESearchRejection::None : ESearchRejection::WrongEndSurface;
		}
#endif
		FNavLocation End;
		const bool bMatchesSurface = ProjectGround(Context, Path->GetEndLocation(), End, EndpointRadius, EndpointHeightTolerance)
			&& IsWithin(End.Location, Destination.Location, EndpointRadius, EndpointHeightTolerance);
		return bMatchesSurface ? ESearchRejection::None : ESearchRejection::WrongEndSurface;
	}

	bool IsSameCandidate(const FNavLocation& A, const FNavLocation& B)
	{
		return A.NodeRef == B.NodeRef && A.Location.Equals(B.Location, 0.5);
	}

#if WITH_RECAST
	bool TryCorridorRoute(const FContext& Context, FNavMeshPath& Path, const FCandidateRejection& Failure,
		int32& RemainingSamples);
#endif

	FCandidateRejection PrepareCandidatePath(const FContext& Context, const FNavPathSharedPtr& Path,
		const FNavLocation& Destination, int32& RemainingSamples, int32* RemainingCorridorSamples = nullptr)
	{
		const ESearchRejection NavigationFailure = ValidateNavigation(Context, Path, Destination);
		if (NavigationFailure != ESearchRejection::None) return {NavigationFailure};
		const FCandidateRejection Failure = ValidateTravel(Context, *Path, RemainingSamples);
		if (Failure.Reason == ESearchRejection::None || Failure.Reason == ESearchRejection::TravelBudget) return Failure;

#if WITH_RECAST
		// An engine corner offset keeps the native corridor and its invalidation metadata.
		FNavMeshPath* MeshPath = Path->CastPath<FNavMeshPath>();
		if (MeshPath && MeshPath->GetPathPoints().Num() > 2)
		{
			TArray<FNavPathPoint> OriginalPoints = MeshPath->GetPathPoints();
			const double Clearance = FMath::Max(0.0f,
				Context.Capsule->GetScaledCapsuleRadius() - Context.NavData->GetConfig().AgentRadius);
			MeshPath->OffsetFromCorners(Clearance + 8.0);
			const auto& Adjusted = MeshPath->GetPathPoints();
			bool bInsideNavigation = true;
			for (int32 Index = 1; Index < Adjusted.Num(); ++Index)
			{
				FNavLocation Start, End;
				if (!IsNavigationLink(Adjusted[Index - 1]) && !CheckGroundNavigation(Context,
					*MeshPath->GetPathPointLocation(Index - 1), *MeshPath->GetPathPointLocation(Index), Start, End))
				{
					bInsideNavigation = false;
					break;
				}
			}
			if (bInsideNavigation && ValidateTravel(Context, *MeshPath, RemainingSamples).Reason == ESearchRejection::None)
			{
				if (Context.DebugClickId)
				{
					UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u route_prepared kind=corner_offset waypoint=%d blocker=%s goal=%s"),
						Context.DebugClickId, Failure.WaypointIndex, *GetNameSafe(Failure.Actor), *Destination.Location.ToCompactString());
				}
				return {};
			}
			MeshPath->GetPathPoints() = MoveTemp(OriginalPoints);
		}
		if (RemainingCorridorSamples && *RemainingCorridorSamples > 0 && MeshPath
			&& TryCorridorRoute(Context, *MeshPath, Failure, *RemainingCorridorSamples))
		{
			return {};
		}
#endif
		return Failure;
	}

	using FObstacleRoute = TArray<FNavLocation, TInlineAllocator<12>>;

	bool FindRouteAroundObstacle(const FGroundCollision& Collision, const FCandidateRejection& Failure,
		const FNavLocation& Start, const FNavLocation& Destination, int32& RemainingSamples,
		TFunctionRef<bool(const FNavLocation&, const FNavLocation&)> CheckNavigation, FObstacleRoute& OutRoute)
	{
		const FContext& Context = Collision.Context;
		const UPrimitiveComponent* Obstacle = Failure.Component;
		if (!Obstacle || RemainingSamples == 0
			|| !IsWithin(Destination.Location, Context.FeetLocation, ObstacleRouteRange, SurfaceHalfHeight)
			|| Obstacle->Bounds.GetBox().GetSize().Size2D() > ObstacleRouteRange)
		{
			return false;
		}

		const bool bUseNavigation = Start.NodeRef != INVALID_NAVNODEREF;
		const FVector Offset(0.0, 0.0, Collision.HalfHeight);
		struct FRoutePoint
		{
			FNavLocation Nav;
			FVector Feet;
			double Cost = TNumericLimits<double>::Max();
			int32 Previous = INDEX_NONE;
			bool bVisited = false;
		};
		constexpr int32 GoalIndex = 1;
		TArray<FRoutePoint, TInlineAllocator<12>> Points;
		Points.Add({Start, Context.FeetLocation, 0.0});
		FVector GoalFeet;
		if (!Collision.FindStandingFeet(Destination.Location, GoalFeet)) return false;
		Points.Add({Destination, GoalFeet});

		const auto AddPoint = [&](const FVector& Guess)
		{
			FNavLocation Nav(Guess);
			FVector Feet;
			if ((!bUseNavigation || ProjectGround(Context, Guess, Nav, DepartureProjectionRadius, SurfaceHalfHeight))
				&& Collision.FindStandingFeet(Nav.Location, Feet))
			{
				if (!bUseNavigation) Nav.Location = Feet;
				if (!Points.ContainsByPredicate([&](const FRoutePoint& Existing) { return IsSameCandidate(Nav, Existing.Nav); }))
				{
					Points.Add({Nav, Feet});
				}
			}
		};

		// Sample around the component's own footprint so a rotated obstacle leaves usable side routes.
		const FVector AxisX = Obstacle->GetForwardVector().GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector AxisY = FVector::CrossProduct(FVector::UpVector, AxisX);
		const FBox LocalBounds = Obstacle->GetLocalBounds().GetBox();
		const FVector Origin = Obstacle->GetComponentTransform().TransformPosition(LocalBounds.GetCenter());
		FVector2D Extent = FVector2D::ZeroVector;
		for (const double X : {LocalBounds.Min.X, LocalBounds.Max.X})
		{
			for (const double Y : {LocalBounds.Min.Y, LocalBounds.Max.Y})
			{
				for (const double Z : {LocalBounds.Min.Z, LocalBounds.Max.Z})
				{
					const FVector Delta = Obstacle->GetComponentTransform().TransformPosition(FVector(X, Y, Z)) - Origin;
					Extent.X = FMath::Max(Extent.X, FMath::Abs(FVector::DotProduct(Delta, AxisX)));
					Extent.Y = FMath::Max(Extent.Y, FMath::Abs(FVector::DotProduct(Delta, AxisY)));
				}
			}
		}
		Extent += FVector2D(Collision.Radius + ObstacleRoutePadding);
		for (const double X : {-Extent.X, 0.0, Extent.X})
		{
			for (const double Y : {-Extent.Y, 0.0, Extent.Y})
			{
				if (X == 0.0 && Y == 0.0) continue;
				FVector Guess = Origin + AxisX * X + AxisY * Y;
				Guess.Z = Context.FeetLocation.Z;
				AddPoint(Guess);
			}
		}
		const FVector Away = Failure.Normal.GetSafeNormal2D();
		if (Failure.WaypointIndex == 1 && !Away.IsNearlyZero())
		{
			AddPoint(Context.FeetLocation + Away * Collision.Radius * 0.65);
		}

		// Verify every leg with the capsule and floor, and the navigation filter when available.
		for (int32 Iteration = 0; Iteration < Points.Num() && RemainingSamples > 0; ++Iteration)
		{
			int32 Closest = INDEX_NONE;
			for (int32 Index = 0; Index < Points.Num(); ++Index)
			{
				if (!Points[Index].bVisited && Points[Index].Cost < ObstacleRouteRange * 2.0
					&& (Closest == INDEX_NONE || Points[Index].Cost < Points[Closest].Cost))
				{
					Closest = Index;
				}
			}
			if (Closest == INDEX_NONE || Closest == GoalIndex) break;
			FRoutePoint& From = Points[Closest];
			From.bVisited = true;
			const FVector Center = Closest == 0 ? Context.Capsule->GetComponentLocation() : From.Feet + Offset;
			for (int32 Index = 1; Index < Points.Num() && RemainingSamples > 0; ++Index)
			{
				FRoutePoint& To = Points[Index];
				const double Cost = From.Cost + FVector::Dist2D(From.Feet, To.Feet);
				if (To.bVisited || Cost >= To.Cost || Cost >= ObstacleRouteRange * 2.0 || !CheckNavigation(From.Nav, To.Nav)) continue;
				if (!bUseNavigation && FMath::Abs(From.Feet.Z - To.Feet.Z) <= GroundSweepLead
					&& Collision.HasWallBetween(Center, To.Feet + Offset, From.Feet.Z)) continue;
				FVector EndFeet;
				FCandidateRejection Rejection;
				if (CheckTravelSegment(Collision, From.Feet, To.Nav.Location, Center, RemainingSamples, EndFeet, Rejection,
					bUseNavigation ? TravelSampleSpacing : DirectSampleSpacing))
				{
					To.Cost = Cost;
					To.Previous = Closest;
				}
			}
		}
		if (Points[GoalIndex].Previous == INDEX_NONE) return false;

		OutRoute.Reset();
		for (int32 Index = GoalIndex; Index != INDEX_NONE; Index = Points[Index].Previous)
		{
			OutRoute.Insert(Points[Index].Nav, 0);
		}
		return true;
	}

#if WITH_RECAST
	bool TraceRouteLeg(const FContext& Context, const ARecastNavMesh& Recast, const FNavLocation& Start,
		const FNavLocation& End, ARecastNavMesh::FRaycastResult& Leg)
	{
		FVector Hit;
		return !ARecastNavMesh::NavMeshRaycast(&Recast, Start.Location, End.Location, Hit, Context.Filter,
			&Context.QueryOwner, Leg) && Leg.bIsRaycastEndInCorridor && Leg.CorridorPolysCount > 0
			&& Leg.CorridorPolys[0] == Start.NodeRef && Leg.GetLastNodeRef() == End.NodeRef;
	}

	bool TryCorridorRoute(const FContext& Context, FNavMeshPath& Path, const FCandidateRejection& Failure,
		int32& RemainingSamples)
	{
		constexpr int32 MaxPolygons = 96;
		constexpr double SearchMargin = 600.0;
		constexpr double PortalFractions[] = {0.5, 0.33, 0.67, 0.17, 0.83, 0.07, 0.93};
		constexpr double MaxPassageWidthInRadii = 3.0;
		constexpr double PassageCenterWeight = 0.6;
		constexpr double PassageHeadingWeight = 0.25;
		constexpr double PassageLeadInRadii = 0.65;
		constexpr double MinPassageLead = 12.0;
		const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData);
		const auto& Points = Path.GetPathPoints();
		if (!Recast || Path.GetBaseActor() || Path.PathCorridor.IsEmpty() || Path.PathCorridor.Num() > MaxPolygons
			|| Path.ContainsAnyCustomLink() || Points.ContainsByPredicate(IsNavigationLink))
		{
			return false;
		}
		struct FPortalPoint
		{
			FVector Feet;
			NavNodeRef Poly;
			NavNodeRef FromPoly = INVALID_NAVNODEREF;
			double Cost = TNumericLimits<double>::Max();
			int32 Previous = INDEX_NONE;
			FVector PassageDirection = FVector::ZeroVector;
			double PassageCenterCost = 0.0;
		};
		struct FOpenPoint
		{
			int32 Index;
			double Cost;
			double Estimate;
			bool operator<(const FOpenPoint& Other) const { return Estimate < Other.Estimate; }
		};
		const FGroundCollision Collision(Context, false);
		const FVector Offset(0.0, 0.0, Collision.HalfHeight);
		const FVector Goal = Points.Last().Location;
		const NavNodeRef GoalPoly = Path.PathCorridor.Last();
		const NavNodeRef StartPoly = Path.PathCorridor[0];
		FVector StartOnPoly;
		if (!Recast->GetClosestPointOnPoly(StartPoly, Context.FeetLocation, StartOnPoly)
			|| !IsWithin(StartOnPoly, Context.FeetLocation, DepartureProjectionRadius, SurfaceHalfHeight)) return false;
		FBox SearchBounds(ForceInit);
		for (const FNavPathPoint& Point : Points) SearchBounds += Point.Location;
		SearchBounds = SearchBounds.ExpandBy(FVector(SearchMargin, SearchMargin, SurfaceHalfHeight));

		TArray<FPortalPoint> Samples{{Context.FeetLocation, StartPoly, INVALID_NAVNODEREF, 0.0}};
		TArray<FOpenPoint> Open{{0, 0.0, FVector::Dist2D(Context.FeetLocation, Goal)}};
		TMap<NavNodeRef, TArray<int32>> ExitsByPoly;
		TSet<NavNodeRef> ExpandedInterior;
		const int32 InitialSamples = RemainingSamples;
		int32 LastPoint = INDEX_NONE;
		int32 ClosestPoint = 0;
		FCandidateRejection Rejection = Failure;
		while (!Open.IsEmpty() && RemainingSamples > 0)
		{
			FOpenPoint Next;
			Open.HeapPop(Next, EAllowShrinking::No);
			const FPortalPoint From = Samples[Next.Index];
			if (Next.Cost != From.Cost) continue;
			if (FVector::DistSquared2D(From.Feet, Goal) < FVector::DistSquared2D(Samples[ClosestPoint].Feet, Goal))
			{
				ClosestPoint = Next.Index;
			}
			const FVector Center = Next.Index == 0 ? Context.Capsule->GetComponentLocation() : From.Feet + Offset;
			FVector Feet;
			if (From.Poly == GoalPoly
				&& CheckTravelSegment(Collision, From.Feet, Goal, Center, RemainingSamples, Feet, Rejection))
			{
				LastPoint = Next.Index;
				break;
			}

			TArray<int32>* Exits = ExitsByPoly.Find(From.Poly);
			const auto AddSample = [&](const FVector& Point, NavNodeRef Poly, TArray<int32>& ExitPoints) -> int32
			{
				if (!SearchBounds.IsInsideOrOn(Point) || !Collision.FindStandingFeet(Point, Feet)) return INDEX_NONE;
				if (const int32* Existing = ExitPoints.FindByPredicate([&](int32 Index)
					{ return Samples[Index].Poly == Poly && Samples[Index].Feet.Equals(Feet, EndpointRadius); }))
				{
					return *Existing;
				}
				const int32 Index = Samples.Add({Feet, Poly, From.Poly});
				ExitPoints.Add(Index);
				return Index;
			};
			if (!Exits)
			{
				if (ExitsByPoly.Num() >= MaxPolygons) continue;
				TArray<int32>& NewExits = ExitsByPoly.Add(From.Poly);
				TArray<FNavigationPortalEdge> Edges;
				if (!Recast->GetPolyNeighbors(From.Poly, Edges) || Edges.IsEmpty()) continue;
				FBox PortalBounds(ForceInit);
				for (const FNavigationPortalEdge& Edge : Edges)
				{
					PortalBounds += Edge.Left;
					PortalBounds += Edge.Right;
				}
				TArray<FNavPoly> Neighbors;
				Recast->GetPolysInBox(PortalBounds.ExpandBy(EndpointRadius), Neighbors, Context.Filter, &Context.QueryOwner);
				FVector SourceCenter;
				const bool bHasSourceCenter = Recast->GetPolyCenter(From.Poly, SourceCenter);
				for (const FNavigationPortalEdge& Edge : Edges)
				{
					FNavMeshNodeFlags Flags;
					if (Edge.Left.Equals(Edge.Right) || !Recast->GetPolyFlags(Edge.ToRef, Flags) || Flags.IsNavLink()
						|| !Neighbors.ContainsByPredicate(
						[&Edge](const FNavPoly& Poly) { return Poly.Ref == Edge.ToRef; })) continue;
					struct FPortalLane
					{
						double Fraction;
						int32 Sample;
					};
					const FVector EdgeDelta = Edge.Right - Edge.Left;
					const double Width = EdgeDelta.Size2D();
					const bool bCheckPassage = bHasSourceCenter && Width > UE_SMALL_NUMBER
						&& Width <= Collision.Radius * MaxPassageWidthInRadii;
					TArray<FPortalLane, TInlineAllocator<UE_ARRAY_COUNT(PortalFractions)>> Lanes;
					bool bHasOpenLane = false;
					bool bHasObstructedLane = false;
					for (const double Fraction : PortalFractions)
					{
						const FVector Point = FMath::Lerp(Edge.Left, Edge.Right, Fraction);
						const int32 Sample = AddSample(Point, Edge.ToRef, NewExits);
						if (bCheckPassage)
						{
							Lanes.Add({Fraction, Sample});
							bHasOpenLane |= Sample != INDEX_NONE;
							bHasObstructedLane |= Sample == INDEX_NONE && SearchBounds.IsInsideOrOn(Point);
						}
					}
					FVector DestinationCenter;
					if (!bHasOpenLane || !bHasObstructedLane
						|| !Recast->GetPolyCenter(Edge.ToRef, DestinationCenter)) continue;

					FVector PassageDirection = FVector::CrossProduct(FVector::UpVector, EdgeDelta).GetSafeNormal2D();
					if (FVector::DotProduct(PassageDirection, DestinationCenter - SourceCenter) < 0.0)
					{
						PassageDirection *= -1.0;
					}
					// A portal is a passage only when its sampled lanes include real capsule obstructions.
					// Center each continuous opening independently if an obstruction splits the portal.
					Lanes.Sort([](const FPortalLane& A, const FPortalLane& B) { return A.Fraction < B.Fraction; });
					for (int32 FirstLane = 0; FirstLane < Lanes.Num();)
					{
						if (Lanes[FirstLane].Sample == INDEX_NONE)
						{
							++FirstLane;
							continue;
						}
						int32 EndLane = FirstLane + 1;
						while (EndLane < Lanes.Num() && Lanes[EndLane].Sample != INDEX_NONE) ++EndLane;
						const double CenterFraction = (Lanes[FirstLane].Fraction + Lanes[EndLane - 1].Fraction) * 0.5;
						for (int32 Lane = FirstLane; Lane < EndLane; ++Lane)
						{
							FPortalPoint& Sample = Samples[Lanes[Lane].Sample];
							const double CenterCost = PassageCenterWeight * Width * FMath::Abs(Lanes[Lane].Fraction - CenterFraction);
							if (Sample.PassageDirection.IsNearlyZero() || CenterCost < Sample.PassageCenterCost)
							{
								Sample.PassageDirection = PassageDirection;
								Sample.PassageCenterCost = CenterCost;
							}
						}
						FirstLane = EndLane;
					}
				}
				if (bHasSourceCenter)
				{
					AddSample(SourceCenter, From.Poly, NewExits);
				}
				Exits = &NewExits;
			}

			// Each transition stays in this convex polygon. Different lanes through the same
			// opening remain distinct because their onward capsule sweeps can differ.
			for (int32 Exit = 0; Exit < Exits->Num() && RemainingSamples > 0; ++Exit)
			{
				const int32 ExitIndex = (*Exits)[Exit];
				FPortalPoint& To = Samples[ExitIndex];
				const FVector Delta = To.Feet - From.Feet;
				const FVector Direction = Delta.GetSafeNormal2D();
				const auto HeadingCost = [&](const FVector& PassageDirection)
				{
					return PassageDirection.IsNearlyZero() ? 0.0 : PassageHeadingWeight * Collision.Radius
						* (1.0 - FVector::DotProduct(Direction, PassageDirection));
				};
				const double Cost = From.Cost + Delta.Size2D() + To.PassageCenterCost
					+ HeadingCost(From.PassageDirection) + HeadingCost(To.PassageDirection);
				if (Cost >= To.Cost || (To.Poly == From.FromPoly && To.Poly != From.Poly)) continue;
				if (CheckTravelSegment(Collision, From.Feet, To.Feet, Center, RemainingSamples, Feet, Rejection))
				{
					To.Cost = Cost;
					To.Previous = Next.Index;
					Open.HeapPush(FOpenPoint{ExitIndex, Cost, Cost + FVector::Dist2D(To.Feet, Goal)});
				}
				else if (Rejection.Component && !ExpandedInterior.Contains(From.Poly))
				{
					// A prop may occupy part of a polygon that Recast still considers convex and open.
					// Sample inside its corners so a capsule can turn between portal lanes.
					ExpandedInterior.Add(From.Poly);
					TArray<FVector> Vertices;
					FVector PolyCenter;
					if (!Recast->GetPolyVerts(From.Poly, Vertices) || !Recast->GetPolyCenter(From.Poly, PolyCenter)) continue;
					for (int32 Vertex = 0; Vertex < Vertices.Num(); ++Vertex)
					{
						const FVector EdgeCenter = (Vertices[Vertex] + Vertices[(Vertex + 1) % Vertices.Num()]) * 0.5;
						for (const FVector& Boundary : {Vertices[Vertex], EdgeCenter})
						{
							const double Inset = FMath::Min(0.5, 0.6 * Collision.Radius
								/ FMath::Max(1.0, FVector::Dist2D(Boundary, PolyCenter)));
							FVector OnPoly;
							if (Recast->GetClosestPointOnPoly(From.Poly, FMath::Lerp(Boundary, PolyCenter, Inset), OnPoly))
							{
								AddSample(OnPoly, From.Poly, *Exits);
							}
						}
					}
				}
			}
		}
		if (LastPoint == INDEX_NONE)
		{
			if (Context.DebugClickId)
			{
				UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u route_rejected kind=corridor_clearance polys=%d samples=%d/%d closest=%s remaining_2d=%.1f blocker=%s component=%s goal=%s"),
					Context.DebugClickId, ExitsByPoly.Num(), InitialSamples - RemainingSamples, InitialSamples,
					*Samples[ClosestPoint].Feet.ToCompactString(), FVector::Dist2D(Samples[ClosestPoint].Feet, Goal),
				*GetNameSafe(Rejection.Actor), *GetNameSafe(Rejection.Component), *Goal.ToCompactString());
			}
			return false;
		}

		TArray<NavNodeRef> Corridor;
		TArray<FVector::FReal> CorridorCost;
		TArray<FNavPathPoint> Route;
		TArray<int32> RouteSamples;
		Route.Add(Points.Last());
		RouteSamples.Add(INDEX_NONE);
		for (int32 Index = LastPoint; Index != INDEX_NONE; Index = Samples[Index].Previous)
		{
			const FPortalPoint& Point = Samples[Index];
			const bool bSamePoly = !Corridor.IsEmpty() && Corridor.Last() == Point.Poly;
			if (!bSamePoly)
			{
				Corridor.Add(Point.Poly);
				CorridorCost.Add(0.0);
			}
			CorridorCost.Last() += FVector::Dist(Point.Feet, Route.Last().Location);
			Route.Add(Index == 0 ? Points[0] : FNavPathPoint(Point.Feet, Point.Poly));
			RouteSamples.Add(Index);
		}
		Algo::Reverse(Corridor);
		Algo::Reverse(CorridorCost);
		Algo::Reverse(Route);
		Algo::Reverse(RouteSamples);

		TArray<FNavPathPoint> PassageRoute{Route[0]};
		TArray<int32> PassageWaypoints;
		int32 StraightPassages = 0;
		for (int32 Index = 1; Index < Route.Num() - 1; ++Index)
		{
			const FPortalPoint& Passage = Samples[RouteSamples[Index]];
			if (Passage.PassageDirection.IsNearlyZero())
			{
				PassageRoute.Add(Route[Index]);
				continue;
			}

			const FNavPathPoint& Previous = PassageRoute.Last();
			const FNavPathPoint& Next = Route[Index + 1];
			const FVector PreviousFeet = PassageRoute.Num() == 1 ? Context.FeetLocation : Previous.Location;
			const double Lead = FMath::Min(PassageLeadInRadii * Collision.Radius, 0.65 * FMath::Min(
				FVector::DotProduct(Passage.Feet - PreviousFeet, Passage.PassageDirection),
				FVector::DotProduct(Next.Location - Passage.Feet, Passage.PassageDirection)));
			const FVector EntryGuess = Passage.Feet - Passage.PassageDirection * Lead;
			const FVector ExitGuess = Passage.Feet + Passage.PassageDirection * Lead;
			FVector Entry;
			FVector Exit;
			ARecastNavMesh::FRaycastResult PassageLeg;
			FVector EntryFeet, ExitFeet, NextFeet;
			const FVector Center = PassageRoute.Num() == 1 ? Context.Capsule->GetComponentLocation() : PreviousFeet + Offset;
			// Keep a short straight crossing through the opening, with any turn after the exit.
			const bool bStraight = Lead >= MinPassageLead && RemainingSamples > 0 && Previous.NodeRef == Passage.FromPoly
				&& Recast->GetClosestPointOnPoly(Passage.FromPoly, EntryGuess, Entry)
				&& Recast->GetClosestPointOnPoly(Passage.Poly, ExitGuess, Exit)
				&& IsWithin(Entry, EntryGuess, EndpointRadius, SurfaceHalfHeight)
				&& IsWithin(Exit, ExitGuess, EndpointRadius, SurfaceHalfHeight)
				&& TraceRouteLeg(Context, *Recast, FNavLocation(Entry, Passage.FromPoly),
					FNavLocation(Exit, Passage.Poly), PassageLeg)
				&& PassageLeg.CorridorPolysCount == 2
				&& CheckTravelSegment(Collision, PreviousFeet, Entry, Center, RemainingSamples, EntryFeet, Rejection)
				&& CheckTravelSegment(Collision, EntryFeet, Exit, EntryFeet + Offset, RemainingSamples, ExitFeet, Rejection)
				&& CheckTravelSegment(Collision, ExitFeet, Next.Location, ExitFeet + Offset, RemainingSamples, NextFeet, Rejection);
			if (bStraight)
			{
				PassageWaypoints.Add(PassageRoute.Emplace(EntryFeet, Passage.FromPoly));
				PassageWaypoints.Add(PassageRoute.Emplace(ExitFeet, Passage.Poly));
				++StraightPassages;
				if (Context.DebugClickId && IsDiagnosticsEnabled())
				{
					UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u passage_planned entry=%s exit=%s"),
						Context.DebugClickId, *EntryFeet.ToCompactString(), *ExitFeet.ToCompactString());
				}
			}
			else
			{
				PassageRoute.Add(Route[Index]);
			}
		}
		PassageRoute.Add(Route.Last());
		Route = MoveTemp(PassageRoute);

		// Remove short zigzags only where both the chosen corridor and the capsule permit the shortcut.
		TArray<FNavPathPoint> Waypoints;
		Waypoints.Add(Route[0]);
		int32 NextPassage = 0;
		for (int32 Index = 0; Index < Route.Num() - 1;)
		{
			const FVector StartFeet = Index == 0 ? Context.FeetLocation : Route[Index].Location;
			const FVector Center = Index == 0 ? Context.Capsule->GetComponentLocation() : StartFeet + Offset;
			int32 Next = Index + 1;
			while (PassageWaypoints.IsValidIndex(NextPassage) && PassageWaypoints[NextPassage] <= Index) ++NextPassage;
			const int32 LastShortcut = FMath::Min(Index + 6, PassageWaypoints.IsValidIndex(NextPassage)
				? PassageWaypoints[NextPassage] : Route.Num() - 1);
			for (int32 End = LastShortcut; End > Next && RemainingSamples > 0; --End)
			{
				ARecastNavMesh::FRaycastResult Leg;
				FVector Hit;
				if (ARecastNavMesh::NavMeshRaycast(Recast, Route[Index].Location, Route[End].Location, Hit,
					Context.Filter, &Context.QueryOwner, Leg) || !Leg.bIsRaycastEndInCorridor
					|| Leg.CorridorPolysCount == 0) continue;
				const auto Crossed = MakeArrayView(Leg.CorridorPolys, Leg.CorridorPolysCount);
				if (Crossed.ContainsByPredicate([&](NavNodeRef Node) { return !Corridor.Contains(Node); })) continue;
				FVector Feet;
				if (CheckTravelSegment(Collision, StartFeet, Route[End].Location, Center, RemainingSamples, Feet, Rejection))
				{
					Next = End;
					break;
				}
			}
			Waypoints.Add(Route[Next]);
			Index = Next;
		}
		Path.GetPathPoints() = MoveTemp(Waypoints);
		Path.PathCorridor = MoveTemp(Corridor);
		Path.PathCorridorCost = MoveTemp(CorridorCost);
		Path.OnPathCorridorUpdated();
		if (Context.DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u route_prepared kind=corridor_clearance polys=%d points=%d samples=%d goal=%s passage_waypoints=%d straight_passages=%d"),
				Context.DebugClickId, Path.PathCorridor.Num(), Path.GetPathPoints().Num(), InitialSamples - RemainingSamples,
				*Path.GetEndLocation().ToCompactString(), PassageWaypoints.Num(), StraightPassages);
		}
		return true;
	}

	bool TryRouteAroundObstacle(const FContext& Context, const FCandidateRejection& Failure,
		const FNavLocation& Destination, FNavMeshPath& Path, int32& RemainingSamples, int32& RemainingAttempts)
	{
		const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData);
		if (!Failure.Component || !Recast || RemainingAttempts <= 0 || Path.PathCorridor.IsEmpty()
			|| Path.ContainsAnyCustomLink() || Path.GetPathPoints().ContainsByPredicate(IsNavigationLink)) return false;
		FNavLocation Start;
		if (!ProjectGround(Context, Context.FeetLocation, Start, DepartureProjectionRadius, SurfaceHalfHeight)) return false;
		--RemainingAttempts;

		FObstacleRoute Route;
		const auto CheckNavigation = [&](const FNavLocation& From, const FNavLocation& To)
		{
			ARecastNavMesh::FRaycastResult Leg;
			return TraceRouteLeg(Context, *Recast, From, To, Leg);
		};
		if (!FindRouteAroundObstacle(FGroundCollision(Context, false), Failure, Start,
			FNavLocation(Destination.Location, Path.PathCorridor.Last()), RemainingSamples, CheckNavigation, Route)) return false;

		TArray<FNavPathPoint> Waypoints;
		TArray<NavNodeRef> Corridor;
		TArray<FVector::FReal> CorridorCost;
		Waypoints.Emplace(Context.FeetLocation, Start.NodeRef);
		for (int32 Index = 1; Index < Route.Num(); ++Index)
		{
			const FNavLocation& From = Route[Index - 1];
			const FNavLocation& To = Route[Index];
			ARecastNavMesh::FRaycastResult Leg;
			if (!TraceRouteLeg(Context, *Recast, From, To, Leg)) return false;
			int32 FirstPoly = 0;
			if (!Corridor.IsEmpty())
			{
				CorridorCost.Last() += Leg.CorridorCost[0];
				FirstPoly = 1;
			}
			for (int32 Poly = FirstPoly; Poly < Leg.CorridorPolysCount; ++Poly)
			{
				Corridor.Add(Leg.CorridorPolys[Poly]);
				CorridorCost.Add(Leg.CorridorCost[Poly]);
			}
			Waypoints.Emplace(To.Location, To.NodeRef);
		}
		Path.GetPathPoints() = MoveTemp(Waypoints);
		Path.PathCorridor = MoveTemp(Corridor);
		Path.PathCorridorCost = MoveTemp(CorridorCost);
		Path.OnPathCorridorUpdated();
		if (Context.DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u route_prepared kind=obstacle_clearance waypoint=%d blocker=%s points=%d goal=%s"),
				Context.DebugClickId, Failure.WaypointIndex, *GetNameSafe(Failure.Actor), Route.Num(), *Destination.Location.ToCompactString());
		}
		return true;
	}

	bool AttachDeparture(const FContext& Context, const ARecastNavMesh& Recast, const FNavLocation& Start,
		const FNavLocation& Anchor, FNavMeshPath& Path)
	{
		if (Path.PathCorridor.IsEmpty() || Path.PathCorridor[0] != Anchor.NodeRef
			|| Path.GetPathPoints().IsEmpty() || IsNavigationLink(Path.GetPathPoints()[0])
			|| !IsWithin(Path.GetStartLocation(), Anchor.Location, EndpointRadius, EndpointHeightTolerance))
		{
			return false;
		}
		if (Start.NodeRef != Anchor.NodeRef)
		{
			// When a short ground ray crosses polygons, retain that real prefix in the native corridor.
			ARecastNavMesh::FRaycastResult Prefix;
			FVector HitLocation;
			if (ARecastNavMesh::NavMeshRaycast(&Recast, Start.Location, Anchor.Location, HitLocation, Context.Filter,
				&Context.QueryOwner, Prefix) || !Prefix.bIsRaycastEndInCorridor || Prefix.CorridorPolysCount < 2
				|| Prefix.CorridorPolys[0] != Start.NodeRef || Prefix.GetLastNodeRef() != Anchor.NodeRef
				|| Path.PathCorridorCost.Num() != Path.PathCorridor.Num())
			{
				return false;
			}
			Path.PathCorridorCost[0] = Prefix.CorridorCost[Prefix.CorridorPolysCount - 1];
			for (int32 Index = Prefix.CorridorPolysCount - 2; Index >= 0; --Index)
			{
				Path.PathCorridor.Insert(Prefix.CorridorPolys[Index], 0);
				Path.PathCorridorCost.Insert(Prefix.CorridorCost[Index], 0);
			}
			Path.OnPathCorridorUpdated();
		}
		Path.GetPathPoints().Insert(FNavPathPoint(Context.FeetLocation, Start.NodeRef), 0);
		return true;
	}
#endif

	bool TryObstacleRoute(const FContext& Context, const FNavPathSharedPtr& Path, const FNavLocation& Destination,
		const FCandidateRejection& Failure, int32& RemainingSamples, int32& RemainingAttempts)
	{
#if WITH_RECAST
		if (Failure.Reason == ESearchRejection::DepartureBlocked || Failure.Reason == ESearchRejection::TravelBlocked)
		{
			if (FNavMeshPath* MeshPath = Path->CastPath<FNavMeshPath>())
			{
				return TryRouteAroundObstacle(Context, Failure, Destination, *MeshPath, RemainingSamples, RemainingAttempts);
			}
		}
#endif
		return false;
	}

	struct FDestinationSearch
	{
		FDestinationSearch(const FContext& InContext, const FVector& InIntent,
			const FNavLocation* InPreviousDestination, FDestination& InResult,
			const TCHAR* InStage = TEXT("nearest"), int32 InPathCheckLimit = MaxPathChecks)
			: Context(InContext), Intent(InIntent), PreviousDestination(InPreviousDestination), Result(InResult)
			, Stage(InStage), PathCheckLimit(InPathCheckLimit)
		{
		}

		bool IsBudgetExhausted() const
		{
			return PathChecks >= PathCheckLimit || Tried.Num() >= MaxCandidateChecks || RemainingSamples == 0;
		}

		void RecordRejection(const FNavLocation& Candidate, FCandidateRejection Rejection, const FNavigationPath* Path = nullptr)
		{
			if (!Context.DebugClickId) return;
			const int32 Index = static_cast<int32>(Rejection.Reason);
			if (++Rejections[Index] != 1) return;
			const int32 PathPoints = Path ? Path->GetPathPoints().Num() : 0;
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u search=%s reject=%s point=%s node=%llu actor=%s component=%s waypoint=%d pathPoints=%d pathStart=%s pathEnd=%s"),
				Context.DebugClickId, Stage, SearchRejectionNames[Index], *Candidate.Location.ToCompactString(),
				static_cast<uint64>(Candidate.NodeRef), *GetNameSafe(Rejection.Actor), *GetNameSafe(Rejection.Component), Rejection.WaypointIndex, PathPoints,
				PathPoints ? *Path->GetStartLocation().ToCompactString() : TEXT("-"),
				PathPoints ? *Path->GetEndLocation().ToCompactString() : TEXT("-"));
		}

		void LogSummary(bool bSelected) const
		{
			if (!Context.DebugClickId) return;
			FString RejectCounts;
			for (int32 Index = 1; Index < SearchRejectionCount; ++Index)
			{
				if (Rejections[Index] > 0)
				{
					RejectCounts.Appendf(TEXT(" %s=%d"), SearchRejectionNames[Index], Rejections[Index]);
				}
			}
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u search=%s result=%s candidates=%d/%d pathChecks=%d/%d travelSamples=%d/%d budgetExhausted=%d rejections=%s"),
				Context.DebugClickId, Stage, bSelected ? TEXT("selected") : TEXT("no_candidate"), Tried.Num(), MaxCandidateChecks,
				PathChecks, PathCheckLimit, MaxTravelSamples - RemainingSamples, MaxTravelSamples,
				IsBudgetExhausted(), RejectCounts.IsEmpty() ? TEXT("none") : *RejectCounts);
			if (bSelected)
			{
				const FNavPathSharedPtr& Path = Result.Path;
				UE_LOG(LogASGroundMoveNavigation, Log,
					TEXT("click=%u search=%s selectedPoint=%s node=%llu pathPoints=%d pathStart=%s pathEnd=%s"),
					Context.DebugClickId, Stage, *Result.Location.Location.ToCompactString(), static_cast<uint64>(Result.Location.NodeRef),
					Path ? Path->GetPathPoints().Num() : 0,
					Path ? *Path->GetStartLocation().ToCompactString() : TEXT("-"),
					Path ? *Path->GetEndLocation().ToCompactString() : TEXT("-"));
			}
		}

		bool TryDeparturePath(const FNavLocation& Destination, const FCandidateRejection& Failure, FNavPathSharedPtr& OutPath)
		{
#if WITH_RECAST
			const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData);
			FNavLocation Start;
			const float Radius = Context.Capsule->GetScaledCapsuleRadius();
			FVector Normal = Failure.Normal.GetSafeNormal2D();
			if (Normal.IsNearlyZero() && Failure.Component)
			{
				Normal = (Context.FeetLocation - Failure.Component->Bounds.Origin).GetSafeNormal2D();
			}
			if (!Recast || Normal.IsNearlyZero() || DeparturePathChecks >= MaxDeparturePathChecks
				|| !ProjectGround(Context, Context.FeetLocation, Start, DepartureProjectionRadius, SurfaceHalfHeight))
			{
				return false;
			}
			const FVector Side = FVector::CrossProduct(FVector::UpVector, Normal);
			const double TowardsGoal = FVector::DotProduct(Side, Destination.Location - Context.FeetLocation) >= 0.0 ? 1.0 : -1.0;
			const FVector Tangent = Side * TowardsGoal;
			const FVector Directions[] = {Normal + Tangent * 2.5, Normal - Tangent * 2.5, Normal * 2.5,
				Normal * 0.5 + Tangent * 1.25, Normal * 0.5 - Tangent * 1.25};
			for (const FVector& Direction : Directions)
			{
				if (DeparturePathChecks >= MaxDeparturePathChecks || IsBudgetExhausted()) break;
				FNavLocation Anchor;
				const FVector Guess = Context.FeetLocation + Direction * Radius;
				if (!ProjectGround(Context, Guess, Anchor, DepartureProjectionRadius, SurfaceHalfHeight)
					|| !HasClearGroundDeparture(Context, Anchor.Location, false))
				{
					continue;
				}

				++PathChecks;
				++DeparturePathChecks;
				FPathFindingQuery Query(&Context.QueryOwner, *Context.NavData, Anchor.Location, Destination.Location, Context.Filter);
				Query.SetNavAgentProperties(Context.Character.GetNavAgentPropertiesRef()).SetAllowPartialPaths(false);
				FPathFindingResult AnchoredResult = Context.NavSystem->FindPathSync(Query);
				FNavMeshPath* Path = AnchoredResult.Path.IsValid() ? AnchoredResult.Path->CastPath<FNavMeshPath>() : nullptr;
				if (!AnchoredResult.IsSuccessful() || !Path || !Path->IsValid() || Path->IsPartial()
					|| !AttachDeparture(Context, *Recast, Start, Anchor, *Path))
				{
					continue;
				}
				const FCandidateRejection Rejection = PrepareCandidatePath(Context, AnchoredResult.Path, Destination, RemainingSamples);
				if (Rejection.Reason != ESearchRejection::None)
				{
					RecordRejection(Destination, Rejection, Path);
					continue;
				}
				OutPath = MoveTemp(AnchoredResult.Path);
				if (Context.DebugClickId)
				{
					UE_LOG(LogASGroundMoveNavigation, Log,
						TEXT("click=%u route_prepared kind=departure_anchor anchor=%s goal=%s blocker=%s"), Context.DebugClickId,
						*Anchor.Location.ToCompactString(), *Destination.Location.ToCompactString(), *GetNameSafe(Failure.Actor));
				}
				return true;
			}
#endif
			return false;
		}

		bool TryCandidate(const FNavLocation& Candidate, bool bExactClick = false, bool bRecoverCorrectedCorridor = false)
		{
			const double IntentDistanceSquared = FVector::DistSquared2D(Context.FeetLocation, Intent);
			const bool bFarIntent = IntentDistanceSquared > FMath::Square(AcceptanceRadius);
			const bool bCloserInHeight = FMath::Abs(Candidate.Location.Z - Intent.Z) + SurfaceHalfHeight
				< FMath::Abs(Context.FeetLocation.Z - Intent.Z);
			if (bFarIntent && !bCloserInHeight && FVector::DistSquared2D(Candidate.Location, Intent) >= IntentDistanceSquared)
			{
				RecordRejection(Candidate, {ESearchRejection::NoProgress});
				return false;
			}
			if (IsBudgetExhausted()) return false;
			if (Tried.ContainsByPredicate([&](const FNavLocation& Entry) { return IsSameCandidate(Entry, Candidate); }))
			{
				RecordRejection(Candidate, {ESearchRejection::Duplicate});
				return false;
			}
			Tried.Add(Candidate);
			FVector StandingFeet;
			FHitResult Floor;
			FCandidateRejection StandingRejection;
			const bool bCheckFloorHeight = bExactClick || bRecoverCorrectedCorridor;
			if (!FGroundCollision(Context, false).FindStandingFeet(Candidate.Location, StandingFeet,
				Context.DebugClickId ? &StandingRejection : nullptr,
				Rejections[static_cast<int32>(ESearchRejection::CapsuleOverlap)] == 0, bCheckFloorHeight ? &Floor : nullptr))
			{
				RecordRejection(Candidate, StandingRejection);
				return false;
			}
			const bool bMatchesFloorHeight = bCheckFloorHeight
				&& FMath::Abs(Floor.ImpactPoint.Z - Intent.Z) <= EndpointHeightTolerance;
			if (bExactClick && !bMatchesFloorHeight)
			{
				RecordRejection(Candidate, {ESearchRejection::WrongEndSurface});
				return false;
			}
			if (CanArrive(Context, Candidate))
			{
				// A snapped point beneath the player shouldn't consume a click farther away.
				if (bFarIntent)
				{
					RecordRejection(Candidate, {ESearchRejection::AlreadyHere});
					return false;
				}
				Result = {Candidate, nullptr};
				return true;
			}

			NavNodeRef QueryEndPoly = INVALID_NAVNODEREF;
#if WITH_RECAST
			if (const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData))
			{
				// Match FindPath's endpoint lookup along polygon boundaries and between floors.
				const FVector QueryEnd = Context.Filter->GetAdjustedEndLocation(Candidate.Location);
				QueryEndPoly = Recast->FindNearestPoly(QueryEnd, Recast->GetDefaultQueryExtent(),
					Context.Filter, &Context.QueryOwner);
				if (QueryEndPoly == INVALID_NAVNODEREF || UnreachablePolys.Contains(QueryEndPoly))
				{
					RecordRejection(Candidate, {QueryEndPoly == INVALID_NAVNODEREF
						? ESearchRejection::NoEndNode : ESearchRejection::CachedUnreachable});
					return false;
				}
			}
#endif

			++PathChecks;
			FPathFindingQuery Query(&Context.QueryOwner, *Context.NavData, Context.FeetLocation,
				Candidate.Location, Context.Filter);
			Query.SetNavAgentProperties(Context.Character.GetNavAgentPropertiesRef()).SetAllowPartialPaths(false);
			FPathFindingResult PathResult = Context.NavSystem->FindPathSync(Query);
			if (!PathResult.IsSuccessful() || !PathResult.Path.IsValid())
			{
				if (PathResult.IsPartial())
				{
					RecordRejection(Candidate, {PathResult.Path->DidSearchReachedLimit()
						? ESearchRejection::NodeLimit : ESearchRejection::PartialPath}, PathResult.Path.Get());
					// A partial route is only a source of candidates for a new complete query.
					const TArray<FNavPathPoint>& PathPoints = PathResult.Path->GetPathPoints();
					if (PathPoints.Num() >= 2)
					{
						const FNavPathPoint& End = PathPoints.Last();
						ForwardHints.Emplace(End.Location, End.NodeRef);
					}
					if (QueryEndPoly != INVALID_NAVNODEREF && !PathResult.Path->DidSearchReachedLimit())
					{
						UnreachablePolys.Add(QueryEndPoly);
					}
				}
				else
				{
					const FNavigationPath* FailedPath = PathResult.Path.Get();
					ESearchRejection Reason = ESearchRejection::QueryFailed;
					if (FailedPath && FailedPath->IsErrorStartLocationNonNavigable()) Reason = ESearchRejection::StartOffNav;
					else if (FailedPath && FailedPath->IsErrorEndLocationNonNavigable()) Reason = ESearchRejection::EndOffNav;
					RecordRejection(Candidate, {Reason}, FailedPath);
				}
				return false;
			}

			FNavPathSharedPtr& Path = PathResult.Path;
			// Recast can return only one point when the player already shares the goal's XY.
			// A real local segment is still needed when a moving body is temporarily occupying that goal.
			if (Path->GetPathPoints().Num() == 1 && !Path->IsPartial()
				&& IsWithin(Context.FeetLocation, Candidate.Location, EndpointRadius, SurfaceHalfHeight)
				&& CheckGroundSegment(Context, Context.FeetLocation, Candidate.Location, false))
			{
				Path->GetPathPoints().Insert(FNavPathPoint(Context.FeetLocation, Candidate.NodeRef), 0);
				Path->GetPathPoints().Last().NodeRef = Candidate.NodeRef;
				if (FNavMeshPath* MeshPath = Path->CastPath<FNavMeshPath>(); MeshPath && MeshPath->PathCorridor.IsEmpty())
				{
					MeshPath->PathCorridor.Add(Candidate.NodeRef);
					MeshPath->PathCorridorCost.Add(0.0);
					MeshPath->OnPathCorridorUpdated();
				}
				Path->MarkReady();
			}
			// Leave the goal fixed while testing other capsule-clear lanes through the navigation corridor.
			const FCandidateRejection PathRejection = PrepareCandidatePath(Context, Path, Candidate, RemainingSamples,
				bMatchesFloorHeight ? &RemainingCorridorSamples : nullptr);
			if (PathRejection.Reason != ESearchRejection::None)
			{
				RecordRejection(Candidate, PathRejection, Path.Get());
				const bool bClearDeparture = PathRejection.Reason == ESearchRejection::DepartureBlocked
					&& TryDeparturePath(Candidate, PathRejection, Path);
				if (!bClearDeparture && !TryObstacleRoute(Context, Path, Candidate, PathRejection, RemainingSamples, RemainingObstacleRoutes))
				{
					return false;
				}
			}
			Result = {Candidate, MoveTemp(Path)};
			return true;
		}

		bool FindInRange(const float Radius, const float HalfHeight, const bool bUseCells, const int32 CandidateLimit,
			const bool bRecoverCorrectedCorridor = false)
		{
			TArray<FNavLocation> Candidates;
			FNavLocation Projected;
			const bool bProjected = ProjectGround(Context, Intent, Projected, Radius, HalfHeight);
			if (bProjected)
			{
				Candidates.Add(Projected);
			}
#if WITH_RECAST
			if (const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData))
			{
				CollectRecastCandidates(*Recast, Radius, HalfHeight, bUseCells, Candidates);
			}
#endif
			if (Context.DebugClickId)
			{
				UE_LOG(LogASGroundMoveNavigation, Log,
					TEXT("click=%u search=%s radius=%.0f height=%.0f projected=%d point=%s gathered=%d candidateLimit=%d"),
					Context.DebugClickId, Stage, Radius, HalfHeight, bProjected,
					bProjected ? *Projected.Location.ToCompactString() : TEXT("-"), Candidates.Num(), CandidateLimit);
			}
			Candidates.Sort([this](const FNavLocation& A, const FNavLocation& B) { return IsCloser(A, B); });
			for (const FNavLocation& Candidate : Candidates)
			{
				if (IsBudgetExhausted() || Tried.Num() >= CandidateLimit)
				{
					break;
				}
				if (TryCandidate(Candidate, false, bRecoverCorrectedCorridor))
				{
					return true;
				}
			}
			return false;
		}

		bool IsCloser(const FNavLocation& A, const FNavLocation& B) const
		{
			const double DistanceA = FVector::Dist2D(Intent, A.Location);
			const double DistanceB = FVector::Dist2D(Intent, B.Location);
			// Group distances within a 2 cm bin before breaking ties. A fuzzy pairwise comparator
			// is not transitive and would make Sort order depend on polygon enumeration order.
			const int32 BinA = FMath::FloorToInt(DistanceA / 2.0);
			const int32 BinB = FMath::FloorToInt(DistanceB / 2.0);
			if (BinA != BinB)
			{
				return BinA < BinB;
			}
			const double HeightA = FMath::Abs(Intent.Z - A.Location.Z);
			const double HeightB = FMath::Abs(Intent.Z - B.Location.Z);
			if (HeightA != HeightB)
			{
				return HeightA < HeightB;
			}
			if (PreviousDestination)
			{
				const double ChangeA = FVector::DistSquared(PreviousDestination->Location, A.Location);
				const double ChangeB = FVector::DistSquared(PreviousDestination->Location, B.Location);
				if (ChangeA != ChangeB)
				{
					return ChangeA < ChangeB;
				}
			}
			return DistanceA == DistanceB ? A.NodeRef < B.NodeRef : DistanceA < DistanceB;
		}

#if WITH_RECAST
		void CollectRecastCandidates(const ARecastNavMesh& Recast, const float Radius, const float HalfHeight,
			const bool bUseCells, TArray<FNavLocation>& Candidates) const
		{
			TArray<FNavPoly> Polys;
			const int32 CellRing = bUseCells ? 1 : 0;
			const float CellHalfSize = bUseCells ? Radius / 3.0f : Radius;
			const FVector CellExtent(CellHalfSize, CellHalfSize, HalfHeight);
			for (int32 X = -CellRing; X <= CellRing; ++X)
			{
				for (int32 Y = -CellRing; Y <= CellRing; ++Y)
				{
					const FVector Center = Intent + FVector(2.0 * X * CellHalfSize, 2.0 * Y * CellHalfSize, 0.0);
					Recast.GetPolysInBox(FBox(Center - CellExtent, Center + CellExtent), Polys,
						Context.Filter, &Context.QueryOwner);
				}
			}

			TSet<NavNodeRef> SeenPolys;
			TArray<FNavLocation> ClosestPoints;
			for (const FNavPoly& Poly : Polys)
			{
				bool bAlreadySeen;
				SeenPolys.Add(Poly.Ref, &bAlreadySeen);
				FVector Closest;
				if (!bAlreadySeen && Recast.GetClosestPointOnPoly(Poly.Ref, Intent, Closest)
					&& IsWithin(Closest, Intent, Radius, HalfHeight))
				{
					ClosestPoints.Emplace(Closest, Poly.Ref);
				}
			}
			ClosestPoints.Sort([this](const FNavLocation& A, const FNavLocation& B) { return IsCloser(A, B); });
			for (const FNavLocation& Closest : TConstArrayView<FNavLocation>(ClosestPoints).Left(MaxPolysToSample))
			{
				AddPolySamples(Recast, Closest, Radius, HalfHeight, Candidates);
			}
			Candidates.Append(ClosestPoints);
		}

		void AddPolySamples(const ARecastNavMesh& Recast, const FNavLocation& Closest, const float Radius,
			const float HalfHeight, TArray<FNavLocation>& Candidates) const
		{
			FVector Center;
			if (!Recast.GetPolyCenter(Closest.NodeRef, Center))
			{
				return;
			}
			if (IsWithin(Center, Intent, Radius, HalfHeight))
			{
				Candidates.Emplace(Center, Closest.NodeRef);
			}
			const FVector TowardCenter = (Center - Closest.Location).GetSafeNormal2D();
			const FVector Inward = TowardCenter.IsNearlyZero() ? FVector::ForwardVector : TowardCenter;
			const FVector Across = FVector::CrossProduct(FVector::UpVector, Inward);
			const FVector Directions[] = {Inward, Across, -Across, -Inward};
			const float Insets[] = {8.0f, 20.0f, Context.Capsule->GetScaledCapsuleRadius()};
			for (const float Offset : Insets)
			{
				for (const FVector& Direction : Directions)
				{
					FVector Point;
					if (Recast.GetClosestPointOnPoly(Closest.NodeRef, Closest.Location + Direction * Offset, Point)
						&& IsWithin(Point, Intent, Radius, HalfHeight))
					{
						Candidates.Emplace(Point, Closest.NodeRef);
					}
				}
			}
		}
#endif

		const FContext& Context;
		const FVector& Intent;
		const FNavLocation* PreviousDestination;
		FDestination& Result;
		TArray<FNavLocation> ForwardHints;
		TArray<FNavLocation> Tried;
		TSet<NavNodeRef> UnreachablePolys;
		int32 Rejections[SearchRejectionCount] = {};
		int32 PathChecks = 0;
		int32 DeparturePathChecks = 0;
		int32 RemainingSamples = MaxTravelSamples;
		int32 RemainingCorridorSamples = MaxCorridorTravelSamples;
		int32 RemainingObstacleRoutes = MaxObstacleRouteAttempts;
		const TCHAR* Stage;
		const int32 PathCheckLimit;
	};

#if WITH_RECAST
	void CollectForwardCandidates(const FContext& Context, const ARecastNavMesh& Recast,
		const FNavLocation& Start, const FVector& Forward, const double Distance, TArray<FNavLocation>& Candidates)
	{
		const double Radius = Context.Capsule->GetScaledCapsuleRadius();
		for (const double Angle : {0.0, -30.0, 30.0})
		{
			const FVector Direction = Forward.RotateAngleAxis(Angle, FVector::UpVector);
			const FVector End = Start.Location + Direction * Distance;
			FVector Boundary = Start.Location;
			ARecastNavMesh::NavMeshRaycast(&Recast, Start.NodeRef, Start.Location, End, Boundary,
				Context.Filter, &Context.QueryOwner);

			const double Reach = FMath::Clamp(FVector::DotProduct(Boundary - Start.Location, Direction), 0.0, Distance);
			const double Insets[] = {EndpointRadius, Radius, 2.0 * Radius, Reach * 0.5};
			for (const double Inset : Insets)
			{
				if (Reach - Inset <= AcceptanceRadius)
				{
					continue;
				}
				const FVector Sample = Start.Location + Direction * (Reach - Inset);
				ARecastNavMesh::FRaycastResult Ray;
				FVector Hit;
				const bool bHit = ARecastNavMesh::NavMeshRaycast(&Recast, Start.Location, Sample, Hit,
					Context.Filter, &Context.QueryOwner, Ray);
				const NavNodeRef EndPoly = Ray.GetLastNodeRef();
				FVector Floor;
				if (!bHit && Ray.CorridorPolys[0] == Start.NodeRef && EndPoly != INVALID_NAVNODEREF
					&& Recast.GetClosestPointOnPoly(EndPoly, Sample, Floor)
					&& FVector::DistSquared2D(Sample, Floor) <= FMath::Square(SegmentProjectionRadius))
				{
					Candidates.Emplace(Floor, EndPoly);
				}
			}
		}
	}
#endif

	bool FindForwardDestination(const FContext& Context, const FVector& Intent,
		const FNavLocation* PreviousDestination, TArray<FNavLocation> Candidates, FDestination& OutDestination)
	{
		const FVector ToIntent = Intent - Context.FeetLocation;
		const FVector Forward = ToIntent.GetSafeNormal2D();
		const double IntentDistance = ToIntent.Size2D();
		if (IntentDistance <= AcceptanceRadius)
		{
			if (Context.DebugClickId)
			{
				UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u search=forward result=skipped reason=inside_acceptance distance=%.1f"),
					Context.DebugClickId, IntentDistance);
			}
			return false;
		}

		const int32 HintCount = Candidates.Num();
		FNavLocation Start;
		bool bStartProjected = false;
#if WITH_RECAST
		const ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Context.NavData);
		bStartProjected = Recast && ProjectGround(Context, Context.FeetLocation, Start,
			Context.Capsule->GetScaledCapsuleRadius(), SurfaceHalfHeight);
		if (bStartProjected)
		{
			CollectForwardCandidates(Context, *Recast, Start, Forward, FMath::Min(IntentDistance, MaxForwardDistance),
				Candidates);
		}
#endif
		if (Context.DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u search=forward startProjected=%d start=%s partialHints=%d rayCandidates=%d rayDistance=%.1f"),
				Context.DebugClickId, bStartProjected, bStartProjected ? *Start.Location.ToCompactString() : TEXT("-"),
				HintCount, Candidates.Num() - HintCount, FMath::Min(IntentDistance, MaxForwardDistance));
		}
		FDestinationSearch Search(Context, Intent, PreviousDestination, OutDestination, TEXT("forward"), MaxForwardPathChecks);
		Candidates.Sort([&Search](const FNavLocation& A, const FNavLocation& B) { return Search.IsCloser(A, B); });
		for (const FNavLocation& Candidate : Candidates)
		{
			if (Search.IsBudgetExhausted())
			{
				break;
			}
			const FVector Delta = Candidate.Location - Context.FeetLocation;
			const bool bMakesProgress = FVector::DotProduct(Delta, Forward) > AcceptanceRadius
				&& FVector::DistSquared2D(Candidate.Location, Intent) < FMath::Square(IntentDistance);
			if (!bMakesProgress)
			{
				Search.RecordRejection(Candidate, {ESearchRejection::NoProgress});
				continue;
			}
			if (Search.TryCandidate(Candidate))
			{
				Search.LogSummary(true);
				UE_LOG(LogASGroundMoveNavigation, Verbose, TEXT("Ground move advances toward %s via %s"),
					*Intent.ToCompactString(), *OutDestination.Location.Location.ToCompactString());
				return true;
			}
		}
		Search.LogSummary(false);
		return false;
	}
}

bool IsDiagnosticsEnabled()
{
#if !UE_BUILD_SHIPPING
	return CVarGroundMoveDebug.GetValueOnGameThread() != 0;
#else
	return false;
#endif
}

uint32 BeginDebugClick()
{
	if (!IsDiagnosticsEnabled()) return 0;
	static uint32 LastClickId = 0;
	if (++LastClickId == 0) ++LastClickId;
	return LastClickId;
}

FContext::FContext(ACharacter& InCharacter, const UObject& InQueryOwner, const uint32 InDebugClickId)
	: Character(InCharacter)
	, QueryOwner(InQueryOwner)
	, World(Character.GetWorld())
	, Capsule(Character.GetCapsuleComponent())
	, Movement(Character.GetCharacterMovement())
	, FeetLocation(Movement && Movement->UpdatedComponent ? Character.GetNavAgentLocation()
		: FNavigationSystem::InvalidLocation)
	, NavSystem(FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	, NavData(NavSystem && FNavigationSystem::IsValidLocation(FeetLocation) && !FeetLocation.ContainsNaN()
		? NavSystem->GetNavDataForProps(Character.GetNavAgentPropertiesRef(), FeetLocation) : nullptr)
	, Filter(NavData ? NavData->GetDefaultQueryFilter() : nullptr)
	, DebugClickId(InDebugClickId)
{
}

bool FContext::HasPhysicalContext() const
{
	return World && Capsule && Movement && FNavigationSystem::IsValidLocation(FeetLocation) && !FeetLocation.ContainsNaN();
}

bool FContext::IsValid() const
{
	return HasPhysicalContext() && NavSystem && NavData && Filter.IsValid();
}

bool ProjectGround(const FContext& Context, const FVector& Point, FNavLocation& OutLocation,
	const float HorizontalExtent, const float VerticalExtent)
{
	const FVector Extent(HorizontalExtent, HorizontalExtent, VerticalExtent);
	return Context.IsValid() && FNavigationSystem::IsValidLocation(Point) && !Point.ContainsNaN()
		&& Context.NavData->ProjectPoint(Point, OutLocation, Extent, Context.Filter, &Context.QueryOwner)
		&& IsWithin(OutLocation.Location, Point, HorizontalExtent, VerticalExtent);
}

bool FindStandingFeet(const FContext& Context, const FVector& Feet, FVector& OutStandingFeet,
	const bool bIncludePawns)
{
	return Context.HasPhysicalContext() && FGroundCollision(Context, bIncludePawns).FindStandingFeet(Feet, OutStandingFeet);
}

bool HasClearCapsule(const FContext& Context, const FVector& Feet, const bool bIncludePawns)
{
	FVector StandingFeet;
	return FindStandingFeet(Context, Feet, StandingFeet, bIncludePawns);
}

bool HasClearGroundSegment(const FContext& Context, const FVector& StartFeet, const FVector& EndFeet,
	const bool bIncludePawns, const bool bRequireNavigation)
{
	return bRequireNavigation ? CheckGroundSegment(Context, StartFeet, EndFeet, bIncludePawns)
		: Context.HasPhysicalContext() && CheckWorldSegment(Context, StartFeet, EndFeet, bIncludePawns, nullptr);
}

bool HasClearGroundDeparture(const FContext& Context, const FVector& EndFeet, const bool bIncludePawns,
	const bool bRequireNavigation)
{
	if (!Context.HasPhysicalContext() || !Context.Movement->IsMovingOnGround()) return false;
	if (!bRequireNavigation)
	{
		return FGroundCollision(Context, bIncludePawns).CanReachFromCurrentCapsule(EndFeet)
			&& CheckWorldSegment(Context, Context.FeetLocation, EndFeet, bIncludePawns, nullptr);
	}
	FNavLocation Start;
	FNavLocation End;
	const float Radius = Context.Capsule->GetScaledCapsuleRadius();
	if (!ProjectGround(Context, Context.FeetLocation, Start, Radius, SurfaceHalfHeight)
		|| !ProjectGround(Context, EndFeet, End, SegmentProjectionRadius, SurfaceHalfHeight)
		|| !IsGroundNavSegmentClear(Context, Start, End))
	{
		return false;
	}
	const FVector SupportedEnd(EndFeet.X, EndFeet.Y, End.Location.Z);
	return FGroundCollision(Context, bIncludePawns).CanReachFromCurrentCapsule(SupportedEnd);
}

bool HasGroundWallAhead(const FContext& Context, const FVector& Direction, const double Distance, FHitResult* OutWallHit)
{
	return Context.World && Context.Capsule && Context.Movement
		&& FGroundCollision(Context, false).HasWallAhead(Direction, Distance, OutWallHit);
}

bool CanCollideWithMass(const FContext& Context)
{
	return Context.HasPhysicalContext() && Context.Movement->UpdatedComponent.Get() == Context.Capsule
		&& Context.Character.GetActorEnableCollision() && Context.Capsule->IsQueryCollisionEnabled()
		&& Context.Capsule->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
}

static bool IsMassApproachClear(const FContext& Context, const FVector& StandingFeet)
{
	const auto* Monsters = Context.World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>();
	if (!Monsters || !CanCollideWithMass(Context))
	{
		return true;
	}

	const float Radius = Context.Capsule->GetScaledCapsuleRadius();
	const float Height = 2.0f * Context.Capsule->GetScaledCapsuleHalfHeight();
	const ASMassMonsterBodyCollision::FBody GoalBody{StandingFeet, Radius, Height};
	const ASMassMonsterBodyCollision::FBody CurrentBody{Context.FeetLocation, Radius, Height};
	double ContactTime = 1.0;
	FVector ContactNormal;
	return !Monsters->IsBodyOccupied(GoalBody) && !Monsters->FindBodyContact(CurrentBody,
		StandingFeet - Context.FeetLocation, ContactTime, ContactNormal);
}

bool CanArrive(const FContext& Context, const FNavLocation& Destination)
{
	FVector StandingFeet;
	return CheckArrivalGeometry(Context, Destination, StandingFeet) && IsMassApproachClear(Context, StandingFeet);
}

bool CanArriveDirect(const FContext& Context, const FVector& Destination, float Radius)
{
	FVector StandingFeet;
	return Context.HasPhysicalContext() && Context.Movement->IsMovingOnGround()
		&& IsWithin(Context.FeetLocation, Destination, Radius, EndpointHeightTolerance)
		&& CheckWorldSegment(Context, Context.FeetLocation, Destination, true, &StandingFeet)
		&& IsMassApproachClear(Context, StandingFeet);
}

void LogTerminalArrivalProbe(const FContext& Context, const FNavLocation& Destination,
	const bool bDirect, const bool bPathFollowingReached)
{
	FNavLocation Start;
	FNavLocation End;
	const bool bStartProjected = !bDirect
		&& ProjectGround(Context, Context.FeetLocation, Start, SegmentProjectionRadius, SurfaceHalfHeight);
	const bool bEndProjected = !bDirect
		&& ProjectGround(Context, Destination.Location, End, SegmentProjectionRadius, SurfaceHalfHeight);
	const bool bNavClear = bStartProjected && bEndProjected && IsGroundNavSegmentClear(Context, Start, End);
	FVector StartFloor = Context.FeetLocation;
	FVector EndFloor = Destination.Location;
	if (bStartProjected) StartFloor.Z = Start.Location.Z;
	if (bEndProjected) EndFloor.Z = End.Location.Z;
	const FGroundCollision Collision(Context, true);
	FVector StartStanding;
	FVector EndStanding;
	FCandidateRejection StartRejection;
	FCandidateRejection EndRejection;
	const bool bStartClear = Collision.FindStandingFeet(StartFloor, StartStanding, &StartRejection, true);
	const bool bEndClear = Collision.FindStandingFeet(EndFloor, EndStanding, &EndRejection, true);
	const bool bWorldClear = bStartClear && bEndClear && Collision.SweepBetween(StartStanding, EndStanding);
	const bool bMassClear = bEndClear && IsMassApproachClear(Context, EndStanding);
	UE_LOG(LogASGroundMoveNavigation, Log,
		TEXT("click=%u terminal_arrival_probe direct=%d engine_reached=%d feet=%s destination=%s project_start=%d:%s:%llu project_end=%d:%s:%llu approved_node=%llu nav_clear=%d stand_start=%d:%s:%s stand_end=%d:%s:%s world_clear=%d mass_clear=%d"),
		Context.DebugClickId, bDirect, bPathFollowingReached, *Context.FeetLocation.ToCompactString(), *Destination.Location.ToCompactString(),
		bStartProjected, *Start.Location.ToCompactString(), static_cast<uint64>(Start.NodeRef),
		bEndProjected, *End.Location.ToCompactString(), static_cast<uint64>(End.NodeRef), static_cast<uint64>(Destination.NodeRef), bNavClear,
		bStartClear, bStartClear ? TEXT("clear") : SearchRejectionNames[static_cast<int32>(StartRejection.Reason)], *GetNameSafe(StartRejection.Actor),
		bEndClear, bEndClear ? TEXT("clear") : SearchRejectionNames[static_cast<int32>(EndRejection.Reason)], *GetNameSafe(EndRejection.Actor),
		bWorldClear, bMassClear);
}

bool PreparePath(const FContext& Context, const FNavPathSharedPtr& Path, const FNavLocation& Destination)
{
	int32 RemainingSamples = MaxTravelSamples;
	int32 RemainingCorridorSamples = MaxCorridorTravelSamples;
	int32 RemainingObstacleRoutes = 1;
	const FCandidateRejection Rejection = PrepareCandidatePath(Context, Path, Destination, RemainingSamples,
		&RemainingCorridorSamples);
	if (Rejection.Reason == ESearchRejection::None
		|| TryObstacleRoute(Context, Path, Destination, Rejection, RemainingSamples, RemainingObstacleRoutes))
	{
		return true;
	}
	if (Context.DebugClickId && IsDiagnosticsEnabled())
	{
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("click=%u path_validation reject=%s feet=%s goal=%s navData=%s pathNavData=%s"),
			Context.DebugClickId, SearchRejectionNames[static_cast<int32>(Rejection.Reason)],
			*Context.FeetLocation.ToCompactString(), *Destination.Location.ToCompactString(),
			*GetNameSafe(Context.NavData), *GetNameSafe(Path ? Path->GetNavigationDataUsed() : nullptr));
	}
	return false;
}

static bool FindPhysicalGroundDetour(const FGroundCollision& Collision, const FVector& Goal, TArray<FVector>& OutPoints)
{
	constexpr int32 TravelSampleLimit = 2048;
	const FContext& Context = Collision.Context;
	const FVector Start = Context.FeetLocation;
	const FVector Forward = (Goal - Start).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector CapsuleOffset(0.0, 0.0, Collision.HalfHeight);
	const double Spacing = FMath::Clamp(0.75 * Collision.Radius, 25.0, 60.0);
	const double StraightDistance = FVector::Dist2D(Start, Goal);
	// An open end of a wall can lie well outside a capsule-sized strip along the click ray.
	// Bound the additional route length and collision samples instead of the lateral displacement.
	const double RouteDistanceLimit = StraightDistance + ObstacleRouteRange;
	const FIntPoint NeighborOffsets[] = {
		{1, 0}, {1, 1}, {1, -1}, {0, 1}, {0, -1}, {-1, 1}, {-1, -1}, {-1, 0}
	};

	struct FGroundPoint
	{
		FIntPoint Cell;
		FVector Feet;
		double Cost;
		int32 Previous;
	};
	struct FOpenPoint
	{
		int32 Index;
		double Cost;
		double Estimate;
		bool operator<(const FOpenPoint& Other) const { return Estimate < Other.Estimate; }
	};
	TArray<FGroundPoint> Points{{FIntPoint::ZeroValue, Start, 0.0, INDEX_NONE}};
	TArray<FOpenPoint> Open{{0, 0.0, StraightDistance}};
	TMap<FIntPoint, int32> PointByCell;
	PointByCell.Add(FIntPoint::ZeroValue, 0);
	int32 RemainingSamples = TravelSampleLimit;
	FCandidateRejection Rejection;
	int32 LastPoint = INDEX_NONE;
	while (!Open.IsEmpty() && RemainingSamples > 0)
	{
		FOpenPoint Next;
		Open.HeapPop(Next, EAllowShrinking::No);
		const FGroundPoint From = Points[Next.Index];
		if (Next.Cost != From.Cost) continue;
		const FVector Center = Next.Index == 0 ? Context.Capsule->GetComponentLocation() : From.Feet + CapsuleOffset;
		FVector Feet;
		if (FVector::DistSquared2D(From.Feet, Goal) <= FMath::Square(2.0 * Spacing)
			&& CheckTravelSegment(Collision, From.Feet, Goal, Center, RemainingSamples, Feet, Rejection, DirectSampleSpacing)
			&& FMath::Abs(Feet.Z - Goal.Z) <= EndpointHeightTolerance)
		{
			LastPoint = Next.Index;
			break;
		}
		for (const FIntPoint& Offset : NeighborOffsets)
		{
			if (RemainingSamples == 0) break;
			const FIntPoint Cell = From.Cell + Offset;
			FVector Sample = Start + Spacing * (Cell.X * Forward + Cell.Y * Side);
			Sample.Z = From.Feet.Z;
			const double Cost = From.Cost + FVector::Dist2D(From.Feet, Sample);
			const double Estimate = Cost + FVector::Dist2D(Sample, Goal);
			if (Estimate > RouteDistanceLimit) continue;
			const int32* KnownIndex = PointByCell.Find(Cell);
			if (KnownIndex && Points[*KnownIndex].Cost <= Cost) continue;
			if (!CheckTravelSegment(Collision, From.Feet, Sample, Center, RemainingSamples, Feet, Rejection, DirectSampleSpacing)
				|| FMath::Abs(Feet.Z - Start.Z) > SurfaceHalfHeight
				|| (KnownIndex && FMath::Abs(Feet.Z - Points[*KnownIndex].Feet.Z) > EndpointHeightTolerance)) continue;

			const FGroundPoint Point{Cell, Feet, Cost, Next.Index};
			int32 Index;
			if (KnownIndex)
			{
				Index = *KnownIndex;
				Points[Index] = Point;
			}
			else
			{
				Index = Points.Add(Point);
				PointByCell.Add(Cell, Index);
			}
			Open.HeapPush(FOpenPoint{Index, Cost, Estimate});
		}
	}
	if (LastPoint == INDEX_NONE)
	{
		if (Context.DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u physical_detour_rejected cells=%d samples=%d/%d budget_exhausted=%d route_limit_cm=%.1f goal=%s"),
				Context.DebugClickId, Points.Num(), TravelSampleLimit - RemainingSamples, TravelSampleLimit,
				RemainingSamples == 0, RouteDistanceLimit, *Goal.ToCompactString());
		}
		return false;
	}

	TArray<FVector> Route{Goal};
	for (int32 Index = LastPoint; Index != INDEX_NONE; Index = Points[Index].Previous) Route.Add(Points[Index].Feet);
	Algo::Reverse(Route);
	OutPoints.Add(Start);
	for (int32 Index = 0; Index < Route.Num() - 1;)
	{
		const FVector Center = Index == 0 ? Context.Capsule->GetComponentLocation() : Route[Index] + CapsuleOffset;
		int32 Next = Index + 1;
		// Keep collision-verified turns while removing the small direction changes from the grid.
		for (int32 End = Route.Num() - 1; End > Next && RemainingSamples > 0; --End)
		{
			FVector Feet;
			if (CheckTravelSegment(Collision, Route[Index], Route[End], Center, RemainingSamples, Feet, Rejection, DirectSampleSpacing))
			{
				Next = End;
				break;
			}
		}
		OutPoints.Add(Route[Next]);
		Index = Next;
	}
	if (Context.DebugClickId)
	{
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("click=%u route_prepared kind=physical_ground_detour cells=%d samples=%d/%d points=%d goal=%s"),
			Context.DebugClickId, Points.Num(), TravelSampleLimit - RemainingSamples, TravelSampleLimit,
			OutPoints.Num(), *Goal.ToCompactString());
	}
	return true;
}

static bool FindPhysicalRoute(const FContext& Context, const FVector& Target, TArray<FVector>& OutPoints, bool bExactGoalOnly)
{
	OutPoints.Reset();
	if (!Context.World || !Context.Capsule || !Context.Movement || !Context.Movement->IsMovingOnGround()
		|| Target.ContainsNaN() || !FNavigationSystem::IsValidLocation(Target))
	{
		return false;
	}
	const FVector Delta = Target - Context.FeetLocation;
	const double TargetDistance = Delta.Size2D();
	const double Distance = FMath::Min(TargetDistance, MaxForwardDistance);
	const FGroundCollision Collision(Context, false);
	FVector ExactFeet = FVector::ZeroVector;
	if (bExactGoalOnly)
	{
		FNavLocation StartNav, GoalNav;
		if (ProjectGround(Context, Context.FeetLocation, StartNav, 50.0f, SurfaceHalfHeight)
			&& ProjectGround(Context, Target, GoalNav, 1.0f, EndpointHeightTolerance)) return false;
		FHitResult Floor;
		if (Distance < TargetDistance || !Collision.FindStandingFeet(Target, ExactFeet, nullptr, false, &Floor)
			|| FMath::Abs(Floor.ImpactPoint.Z - Target.Z) > EndpointHeightTolerance)
		{
			return false;
		}
	}
	if (Distance <= UE_KINDA_SMALL_NUMBER)
	{
		FVector StandingFeet;
		if (FMath::Abs(Delta.Z) > SurfaceHalfHeight || !Collision.FindStandingFeet(Context.FeetLocation, StandingFeet)) return false;
		if (bExactGoalOnly && FMath::Abs(StandingFeet.Z - ExactFeet.Z) > EndpointHeightTolerance) return false;
		OutPoints = {Context.FeetLocation, StandingFeet};
		return true;
	}
	const FVector Direction = Delta.GetSafeNormal2D();
	const FVector Offset(0.0, 0.0, Collision.HalfHeight);
	FVector SafeFeet = Context.FeetLocation;
	FVector SafeCenter = Context.Capsule->GetComponentLocation();
	double SafeDistance = 0.0;
	FCandidateRejection Blocker;
	int32 RemainingSamples = FMath::CeilToInt(MaxForwardDistance / DirectSampleSpacing) + 4;
	const auto TryAdvance = [&](double Along)
	{
		FVector Guess = Context.FeetLocation + Direction * Along;
		Guess.Z = SafeFeet.Z;
		FVector EndFeet;
		FCandidateRejection Rejection;
		if (!CheckTravelSegment(Collision, SafeFeet, Guess, SafeCenter, RemainingSamples, EndFeet, Rejection))
		{
			if (!Blocker.Component && Rejection.Component) Blocker = Rejection;
			return false;
		}
		SafeFeet = EndFeet;
		SafeCenter = EndFeet + Offset;
		SafeDistance = Along;
		return true;
	};
	for (int32 Step = 1; SafeDistance < Distance; ++Step)
	{
		const double Along = FMath::Min(Step * DirectSampleSpacing, Distance);
		if (TryAdvance(Along)) continue;
		double BlockedDistance = Along;
		for (int32 Refinement = 0; Refinement < 4; ++Refinement)
		{
			const double Middle = (SafeDistance + BlockedDistance) * 0.5;
			if (!TryAdvance(Middle)) BlockedDistance = Middle;
		}
		break;
	}
	if (SafeDistance >= Distance && (!bExactGoalOnly || FMath::Abs(SafeFeet.Z - ExactFeet.Z) <= EndpointHeightTolerance))
	{
		OutPoints = {Context.FeetLocation, SafeFeet};
		return true;
	}
	FNavLocation LocalNav;
	const bool bCanSearchPhysicalRoute = SafeDistance < Distance && Blocker.Component
		&& FMath::Abs(Delta.Z) <= SurfaceHalfHeight && TargetDistance <= MaxForwardDistance
		&& (bExactGoalOnly || !(ProjectGround(Context, Context.FeetLocation, LocalNav, 50.0f, SurfaceHalfHeight)
			&& ProjectGround(Context, Target, LocalNav, 150.0f, SurfaceHalfHeight)));
	const bool bCanRouteAroundObstacle = bCanSearchPhysicalRoute && TargetDistance <= ObstacleRouteRange
		&& Blocker.Component->Bounds.GetBox().GetSize().Size2D() <= ObstacleRouteRange;
	if (Context.DebugClickId && SafeDistance < Distance)
	{
		const UPrimitiveComponent* Obstacle = Blocker.Component;
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("click=%u physical_blocked mode=%s safe_cm=%.1f target_cm=%.1f actor=%s component=%s footprint=%s normal=%s grid_route_eligible=%d local_route_eligible=%d"),
			Context.DebugClickId, bExactGoalOnly ? TEXT("exact") : TEXT("fallback"), SafeDistance, Distance,
			*GetNameSafe(Blocker.Actor), *GetNameSafe(Obstacle),
			Obstacle ? *Obstacle->Bounds.GetBox().GetSize().ToCompactString() : TEXT("-"),
			*Blocker.Normal.ToCompactString(), bCanSearchPhysicalRoute, bCanRouteAroundObstacle);
	}
	if (bCanSearchPhysicalRoute)
	{
		// The physical target may be inside the obstacle. Compare nearby standing points by distance to the click.
		TArray<FVector, TInlineAllocator<16>> Goals;
		FVector StandingFeet;
		const FVector SearchOrigin(Target.X, Target.Y, SafeFeet.Z);
		if (bExactGoalOnly)
		{
			Goals.Add(ExactFeet);
		}
		else if (Collision.FindStandingFeet(SearchOrigin, StandingFeet))
		{
			Goals.Add(StandingFeet);
		}
		else
		{
			constexpr double GoalStep = 32.0;
			for (int32 Bearing = 0; Bearing < 16; ++Bearing)
			{
				const FVector BearingDirection = Direction.RotateAngleAxis(22.5 * Bearing, FVector::UpVector);
				for (double Radius = GoalStep; Radius <= DirectGoalCorrection; Radius += GoalStep)
				{
					if (!Collision.FindStandingFeet(SearchOrigin + BearingDirection * Radius, StandingFeet)) continue;
					double Lower = Radius - GoalStep;
					double Upper = Radius;
					for (int32 Refinement = 0; Refinement < 4; ++Refinement)
					{
						const double Middle = (Lower + Upper) * 0.5;
						FVector Candidate;
						if (Collision.FindStandingFeet(SearchOrigin + BearingDirection * Middle, Candidate))
						{
							Upper = Middle;
							StandingFeet = Candidate;
						}
						else
						{
							Lower = Middle;
						}
					}
					if (!Goals.ContainsByPredicate([&](const FVector& Existing) { return Existing.Equals(StandingFeet, EndpointRadius); }))
					{
						Goals.Add(StandingFeet);
					}
					break;
				}
			}
		}
		Goals.Sort([&](const FVector& A, const FVector& B)
		{
			return FVector::DistSquared2D(A, Target) < FVector::DistSquared2D(B, Target);
		});
		int32 ObstacleSamples = MaxDirectObstacleSamples;
		Blocker.WaypointIndex = 1;
		const double SafeDistanceToTarget = FVector::DistSquared2D(SafeFeet, Target);
		const double MinimumProgress = FMath::Square(FMath::Min(Distance, static_cast<double>(AcceptanceRadius)));
		for (const FVector& Goal : TConstArrayView<FVector>(Goals).Left(bCanRouteAroundObstacle ? MaxDirectGoalRoutes : 0))
		{
			if (FVector::DistSquared2D(Goal, Target) >= SafeDistanceToTarget) break;
			if (FVector::DistSquared2D(Goal, Context.FeetLocation) < MinimumProgress) continue;
			FObstacleRoute Route;
			if (FindRouteAroundObstacle(Collision, Blocker, FNavLocation(Context.FeetLocation), FNavLocation(Goal),
				ObstacleSamples, [](const FNavLocation&, const FNavLocation&) { return true; }, Route))
			{
				for (const FNavLocation& Point : Route) OutPoints.Add(Point.Location);
				if (Context.DebugClickId)
				{
					UE_LOG(LogASGroundMoveNavigation, Log,
						TEXT("click=%u route_prepared kind=physical_obstacle_nav_unavailable blocker=%s points=%d goal=%s"),
						Context.DebugClickId, *GetNameSafe(Blocker.Actor), OutPoints.Num(), *Goal.ToCompactString());
				}
				return true;
			}
		}
		if (Context.DebugClickId && bCanRouteAroundObstacle)
		{
			UE_LOG(LogASGroundMoveNavigation, Log, TEXT("click=%u physical_local_route_rejected standing_goals=%d samples=%d/%d"),
				Context.DebugClickId, Goals.Num(), MaxDirectObstacleSamples - ObstacleSamples, MaxDirectObstacleSamples);
		}
		if (!Goals.IsEmpty() && FVector::DistSquared2D(Goals[0], Target) < SafeDistanceToTarget
			&& FVector::DistSquared2D(Goals[0], Context.FeetLocation) >= MinimumProgress
			&& FindPhysicalGroundDetour(Collision, Goals[0], OutPoints)) return true;
	}
	if (bExactGoalOnly || SafeDistance < FMath::Min(Distance, static_cast<double>(AcceptanceRadius))) return false;
	OutPoints = {Context.FeetLocation, SafeFeet};
	return true;
}

bool FindDirectRoute(const FContext& Context, const FVector& Target, TArray<FVector>& OutPoints)
{
	return FindPhysicalRoute(Context, Target, OutPoints, false);
}

bool FindDestination(const FContext& Context, const FVector& Intent, const bool bHasWalkableSurface,
	FDestination& OutDestination, const FNavLocation* PreviousDestination)
{
	const auto TryExactPhysicalRoute = [&]()
	{
		TArray<FVector> Points;
		if (!bHasWalkableSurface || !FindPhysicalRoute(Context, Intent, Points, true)) return false;
		OutDestination = {FNavLocation(Points.Last()), nullptr, MoveTemp(Points)};
		return true;
	};
	if (!Context.IsValid() || !FNavigationSystem::IsValidLocation(Intent) || Intent.ContainsNaN())
	{
		if (TryExactPhysicalRoute()) return true;
		if (Context.DebugClickId)
		{
			UE_LOG(LogASGroundMoveNavigation, Log,
				TEXT("click=%u search=nearest result=invalid_context_or_intent world=%s navSystem=%s navData=%s filter=%d pawn=%s capsule=%s movement=%s feet=%s intent=%s"),
				Context.DebugClickId, *GetNameSafe(Context.World), *GetNameSafe(Context.NavSystem), *GetNameSafe(Context.NavData),
				Context.Filter.IsValid(), *GetNameSafe(&Context.Character), *GetNameSafe(Context.Capsule), *GetNameSafe(Context.Movement),
				*Context.FeetLocation.ToCompactString(), *Intent.ToCompactString());
		}
		return false;
	}

	FDestinationSearch Search(Context, Intent, PreviousDestination, OutDestination);
	FNavLocation Direct;
	const bool bDirectProjected = bHasWalkableSurface && ProjectGround(Context, Intent, Direct, 1.0f, SurfaceHalfHeight);
	if (Context.DebugClickId)
	{
		const FNavDataConfig& Config = Context.NavData->GetConfig();
		UE_LOG(LogASGroundMoveNavigation, Log,
			TEXT("click=%u search=nearest intent=%s navData=%s navConfig=%s navRadius=%.1f navHeight=%.1f queryExtent=%s directProbe=%d directProjected=%d projectedPoint=%s"),
			Context.DebugClickId, *Intent.ToCompactString(), *GetPathNameSafe(Context.NavData), *Config.Name.ToString(),
			Config.AgentRadius, Config.AgentHeight, *Config.DefaultQueryExtent.ToCompactString(), bHasWalkableSurface,
			bDirectProjected, bDirectProjected ? *Direct.Location.ToCompactString() : TEXT("-"));
	}
	if (bDirectProjected && Search.TryCandidate(Direct, true))
	{
		Search.LogSummary(true);
		return true;
	}
	if (TryExactPhysicalRoute()) return true;
	// Reserve some geometry checks for wider rings on dense or obstructed tiles.
	const int32 RangeCount = static_cast<int32>(UE_ARRAY_COUNT(NarrowSearchRadii)
		+ (bHasWalkableSurface ? 0 : UE_ARRAY_COUNT(WideSearchRadii)));
	int32 RangeIndex = 0;
	for (const float Radius : NarrowSearchRadii)
	{
		const int32 CandidateLimit = MaxCandidateChecks * ++RangeIndex / RangeCount;
		if (!Search.IsBudgetExhausted()
			&& Search.FindInRange(Radius, SurfaceHalfHeight, false, CandidateLimit, bHasWalkableSurface))
		{
			Search.LogSummary(true);
			return true;
		}
	}
	if (!bHasWalkableSurface)
	{
		for (const float Radius : WideSearchRadii)
		{
			const int32 CandidateLimit = MaxCandidateChecks * ++RangeIndex / RangeCount;
			if (!Search.IsBudgetExhausted() && Search.FindInRange(Radius, WideHalfHeight, true, CandidateLimit))
			{
				Search.LogSummary(true);
				return true;
			}
		}
	}

	Search.LogSummary(false);
	if (FindForwardDestination(Context, Intent, PreviousDestination, MoveTemp(Search.ForwardHints), OutDestination))
	{
		return true;
	}

	UE_LOG(LogASGroundMoveNavigation, Verbose, TEXT("%s at %s (%d candidates, %d path queries)"),
		Search.IsBudgetExhausted() ? TEXT("Ground move search budget exhausted") : TEXT("No reachable ground move destination"),
		*Intent.ToCompactString(), Search.Tried.Num(), Search.PathChecks);
	return false;
}
}
