#pragma once

#include "CoreMinimal.h"
#include "Navigation/PathFollowingComponent.h"
#include "ASPlayerGroundPathFollowingComponent.generated.h"

class ACharacter;
class UASMassMonsterTargetQuerySubsystem;
class UCharacterMovementComponent;
struct FHitResult;

namespace ASPlayerGroundMoveNavigation
{
	struct FContext;
}

namespace ASMassMonsterBodyCollision
{
	struct FBody;
}

UCLASS()
class APOCALYPSESURVIVAL_API UASPlayerGroundPathFollowingComponent : public UPathFollowingComponent
{
	GENERATED_BODY()

public:
	FAIRequestID RequestGroundMove(const FAIMoveRequest& MoveRequest, const FNavPathSharedPtr& InPath,
		const FNavLocation& Destination, uint32 DebugClickId = 0, bool bHeldRetarget = false);
	FAIRequestID RequestDirectGroundMove(const TArray<FVector>& Points, uint32 DebugClickId = 0, bool bHeldRetarget = false);
	bool IsFollowingGroundGoal(const FVector& Goal, bool bDirect) const;
	bool IsTraversingGroundMoveLink() const;
	uint32 GetActiveDebugClickId() const;
	void AbortGroundMove();
	void TickGroundMove();

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void Cleanup() override;
	virtual void OnNewPawn(APawn* NewPawn) override;
	virtual bool HandlePathUpdateEvent() override;
	virtual int32 DetermineStartingPathPoint(const FNavigationPath* ConsideredPath) const override;
	virtual void SetMoveSegment(int32 SegmentStartIndex) override;
	virtual void UpdatePathSegment() override;
	virtual void FollowPathSegment(float DeltaTime) override;
	virtual bool UpdateBlockDetection() override;
	virtual bool HasReachedCurrentTarget(const FVector& CurrentLocation) const override;
	virtual bool HasReachedDestination(const FVector& CurrentLocation) const override;

private:
	struct FDetour
	{
		TArray<FVector, TInlineAllocator<2>> Waypoints;
		FVector Rejoin = FVector::ZeroVector;
		int32 Side = 0;
		int32 NextWaypoint = 0;

		bool IsRejoining() const { return NextWaypoint == Waypoints.Num(); }
		const FVector& GetTarget() const { return IsRejoining() ? Rejoin : Waypoints[NextWaypoint]; }
		void AdvancePastReachedWaypoints(const FVector& Feet);
	};

	struct FDeferredFinish
	{
		FAIRequestID RequestId = FAIRequestID::InvalidRequest;
		uint32 Generation = 0;
	};

	void HandleRequestFinished(FAIRequestID RequestId, const FPathFollowingResult& Result);
	FAIRequestID RequestGroundMoveInternal(const FAIMoveRequest& MoveRequest, const FNavPathSharedPtr& InPath,
		const FNavLocation& Destination, bool bDirect, uint32 DebugClickId, bool bHeldRetarget);
	void AdjustGroundMoveInput(UPathFollowingComponent* FollowingComponent, FVector& MoveInput);
	void AdjustDirectGroundMoveInput(const UCharacterMovementComponent& Movement, FVector& MoveInput);
	void ResetDirectProgress();
	void EvaluateGroundMove(const ASPlayerGroundMoveNavigation::FContext& Context,
		const UCharacterMovementComponent& Movement, const UASMassMonsterTargetQuerySubsystem* Monsters,
		double InputMagnitude, double Now);
	bool TryContinueHeldDetour(FDetour Previous, const FVector& PreviousDirection,
		const ASPlayerGroundMoveNavigation::FContext& Context, const UCharacterMovementComponent& Movement);
	bool CanContinueDetour(const FDetour& Candidate, const ASPlayerGroundMoveNavigation::FContext& Context,
		const ASMassMonsterBodyCollision::FBody& Body, const UASMassMonsterTargetQuerySubsystem* Monsters, double InputMagnitude = 1.0) const;
	TOptional<FDetour> FindTwoWaypointDetour(const ASPlayerGroundMoveNavigation::FContext& Context,
		const ASMassMonsterBodyCollision::FBody& Body, const UASMassMonsterTargetQuerySubsystem* Monsters,
		const FVector& Rejoin, float StepHeight, int32 PreferredSide, double InputMagnitude) const;
	void UpdateDetourPhase(const FVector& Feet);
	bool HasActiveGroundMove() const;
	bool CanReachGroundDestination(const FNavLocation& Destination) const;
	bool CanSteer(const UCharacterMovementComponent* Movement) const;
	bool IsFinalGroundSegment() const;
	bool ShouldLogGroundProgress(double Now);
	void LogGroundProgress(const UCharacterMovementComponent* Movement, const TCHAR* State,
		const FVector& OriginalInput, const FVector& MoveInput, bool bDispatch = true) const;
	void LogForwardWallHit(const FHitResult& Hit, double Now);
	void SetGroundBlocked(bool bBlocked, double Now, const TCHAR* Reason = TEXT("clear"));
	void QueueBlockedFinish();
	void ClearSteering();
	void ClearGroundMove();

	FAIRequestID GroundRequestId = FAIRequestID::InvalidRequest;
	uint32 GroundMoveGeneration = 0;
	uint32 GroundDebugClickId = 0;
	double GroundDebugStartTime = 0.0;
	double NextDebugSampleTime = 0.0;
	double NextDebugWallTime = 0.0;
	TWeakObjectPtr<ACharacter> GroundCharacter;
	FNavLocation GroundDestination;
	const FNavigationPath* ValidatedGroundPathStart = nullptr;
	FDeferredFinish DeferredFinish;
	TOptional<FDetour> Detour;
	double NextForwardCheck = 0.0;
	double NextTwoWaypointCheck = 0.0;
	double BlockedSince = -1.0;
	double DirectBestDistance = 0.0;
	double DirectLastProgressTime = 0.0;
	bool bDirectGroundMove = false;
};
