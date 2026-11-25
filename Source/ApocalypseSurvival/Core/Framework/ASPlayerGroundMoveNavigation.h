#pragma once

#include "AI/Navigation/NavigationTypes.h"
#include "Logging/LogMacros.h"
#include "NavigationSystemTypes.h"

class ACharacter;
class ANavigationData;
class UCapsuleComponent;
class UCharacterMovementComponent;
class UNavigationSystemV1;
class UWorld;
struct FHitResult;

DECLARE_LOG_CATEGORY_EXTERN(LogASGroundMoveNavigation, Log, All);

namespace ASPlayerGroundMoveNavigation
{
	inline constexpr float AcceptanceRadius = 15.0f;
	inline constexpr double SharpCornerDirectionDot = 0.866;
	bool IsDiagnosticsEnabled();
	uint32 BeginDebugClick();

	struct FContext
	{
		FContext(ACharacter& InCharacter, const UObject& InQueryOwner, uint32 InDebugClickId = 0);
		bool HasPhysicalContext() const;
		bool IsValid() const;

		ACharacter& Character;
		const UObject& QueryOwner;
		UWorld* const World;
		const UCapsuleComponent* const Capsule;
		const UCharacterMovementComponent* const Movement;
		const FVector FeetLocation;
		UNavigationSystemV1* const NavSystem;
		const ANavigationData* const NavData;
		const FSharedConstNavQueryFilter Filter;
		uint32 DebugClickId;
	};

	struct FDestination
	{
		FNavLocation Location;
		// A nearby standing point can be validated without a NavMesh path.
		FNavPathSharedPtr Path;
		TArray<FVector> DirectPoints;
	};

	bool ProjectGround(const FContext& Context, const FVector& Point, FNavLocation& OutLocation,
		float HorizontalExtent, float VerticalExtent);
	bool FindStandingFeet(const FContext& Context, const FVector& Feet, FVector& OutStandingFeet,
		bool bIncludePawns);
	bool HasClearCapsule(const FContext& Context, const FVector& Feet, bool bIncludePawns);
	bool HasClearGroundSegment(const FContext& Context, const FVector& StartFeet, const FVector& EndFeet,
		bool bIncludePawns, bool bRequireNavigation = true);
	bool HasClearGroundDeparture(const FContext& Context, const FVector& EndFeet, bool bIncludePawns,
		bool bRequireNavigation = true);
	bool HasGroundWallAhead(const FContext& Context, const FVector& Direction, double Distance, FHitResult* OutWallHit = nullptr);
	bool CanCollideWithMass(const FContext& Context);
	bool CanArrive(const FContext& Context, const FNavLocation& Destination);
	bool CanArriveDirect(const FContext& Context, const FVector& Destination, float Radius);
	void LogTerminalArrivalProbe(const FContext& Context, const FNavLocation& Destination,
		bool bDirect, bool bPathFollowingReached);

	bool PreparePath(const FContext& Context, const FNavPathSharedPtr& Path, const FNavLocation& Destination);
	bool FindDirectRoute(const FContext& Context, const FVector& Target, TArray<FVector>& OutPoints);
	bool FindDestination(const FContext& Context, const FVector& Intent, bool bHasWalkableSurface,
		FDestination& OutDestination, const FNavLocation* PreviousDestination = nullptr);
}
