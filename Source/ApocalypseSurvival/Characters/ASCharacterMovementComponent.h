#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "ASCharacterMovementComponent.generated.h"

class FASGroundPathSavedMove;

UCLASS()
class APOCALYPSESURVIVAL_API UASCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	// For a waypoint-capped move, the path input magnitude encodes distance, not speed.
	static constexpr double GroundPathWaypointEncodingDistance = 128.0;
	void SetGroundPathSteering(bool bInstantTurn, bool bClampAtWaypoint = false);
	bool CanUseGroundPathSteering() const;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

protected:
	virtual void ControlledCharacterMove(const FVector& InputVector, float DeltaSeconds) override;
	virtual void MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags, const FVector& NewAccel) override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
	virtual void PhysWalking(float DeltaTime, int32 Iterations) override;
	virtual void MoveAlongFloor(const FVector& InVelocity, float DeltaSeconds, FStepDownResult* OutStepDownResult) override;
	virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep,
		FHitResult* OutHit, ETeleportType Teleport) override;
	virtual bool CanStepUp(const FHitResult& Hit) const override;

private:
	friend class FASGroundPathSavedMove;
	struct FGroundPathWaypointMove;

	void HandleGroundStepHit(const FVector& Start, const FVector& RequestedDelta, const FHitResult* Hit);
	uint8 PendingGroundPathFlags = 0;
	uint8 ActiveGroundPathFlags = 0;
	FGroundPathWaypointMove* GroundPathWaypointMove = nullptr;
	uint32 LastLoggedGroundClickId = 0;
	double LastGroundCollisionLogTime = -1.0;
	TWeakObjectPtr<UPrimitiveComponent> LastGroundCollisionComponent;
};
