#include "Characters/ASCharacterMovementComponent.h"

#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/Framework/ASPlayerGroundMoveNavigation.h"
#include "Core/Framework/ASPlayerGroundPathFollowingComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASCharacterMovementComponent)

namespace
{
	// Virtual body contacts have no primitive component and cannot be used as steps.
	constexpr int32 MassBodyHitItem = INDEX_NONE - 1;
	constexpr uint8 GroundPathTurnFlag = FSavedMove_Character::FLAG_Custom_0;
	constexpr uint8 GroundPathClampFlag = FSavedMove_Character::FLAG_Custom_1;
	constexpr uint8 GroundPathFlagMask = GroundPathTurnFlag | GroundPathClampFlag;
	constexpr double GroundPathPositionTolerance = 0.05;
	constexpr double GroundPathCombineDirectionDot = 0.9999;
}

class FASGroundPathSavedMove final : public FSavedMove_Character
{
public:
	virtual void Clear() override
	{
		FSavedMove_Character::Clear();
		GroundPathFlags = 0;
	}

	virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, const FVector& NewAcceleration,
		FNetworkPredictionData_Client_Character& ClientData) override
	{
		FSavedMove_Character::SetMoveFor(Character, InDeltaTime, NewAcceleration, ClientData);
		const auto* Movement = Cast<UASCharacterMovementComponent>(Character->GetCharacterMovement());
		GroundPathFlags = Movement && Movement->CanUseGroundPathSteering() ? Movement->ActiveGroundPathFlags : 0;
		// Each encoded distance is measured from the position at the start of this move.
		bForceNoCombine |= (GroundPathFlags & GroundPathClampFlag) != 0;
	}

	virtual uint8 GetCompressedFlags() const override
	{
		return FSavedMove_Character::GetCompressedFlags() | GroundPathFlags;
	}

	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
	{
		return FSavedMove_Character::CanCombineWith(NewMove, Character, MaxDelta)
			&& ((GroundPathFlags & GroundPathTurnFlag) == 0
				|| FVector::DotProduct(AccelNormal, NewMove->AccelNormal) >= GroundPathCombineDirectionDot);
	}

private:
	uint8 GroundPathFlags = 0;
};

namespace
{
	class FASGroundPathClientPrediction final : public FNetworkPredictionData_Client_Character
	{
	public:
		explicit FASGroundPathClientPrediction(const UCharacterMovementComponent& Movement)
			: FNetworkPredictionData_Client_Character(Movement)
		{
		}

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return MakeShared<FASGroundPathSavedMove>();
		}
	};
}

struct UASCharacterMovementComponent::FGroundPathWaypointMove
{
	double RemainingDistance = 0.0;
	FVector CarryVelocity = FVector::ZeroVector;
	bool bReachedWaypoint = false;
	bool bBlocked = false;
};

void UASCharacterMovementComponent::SetGroundPathSteering(bool bInstantTurn, bool bClampAtWaypoint)
{
	PendingGroundPathFlags = 0;
	if (bInstantTurn && CanUseGroundPathSteering() && CharacterOwner->IsLocallyControlled())
	{
		PendingGroundPathFlags = GroundPathTurnFlag | (bClampAtWaypoint ? GroundPathClampFlag : 0);
	}
}

FNetworkPredictionData_Client* UASCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData && CharacterOwner && CharacterOwner->IsA<AASPlayerCharacter>()
		&& CharacterOwner->GetLocalRole() == ROLE_AutonomousProxy && CharacterOwner->IsLocallyControlled() && IsNetMode(NM_Client))
	{
		const_cast<UASCharacterMovementComponent*>(this)->ClientPredictionData = new FASGroundPathClientPrediction(*this);
	}
	return Super::GetPredictionData_Client();
}

void UASCharacterMovementComponent::ControlledCharacterMove(const FVector& InputVector, float DeltaSeconds)
{
	TGuardValue<uint8> GroundPathFlags(ActiveGroundPathFlags, PendingGroundPathFlags);
	PendingGroundPathFlags = 0;
	Super::ControlledCharacterMove(InputVector, DeltaSeconds);
}

void UASCharacterMovementComponent::MoveAutonomous(float ClientTimeStamp, float DeltaTime, uint8 CompressedFlags,
	const FVector& NewAccel)
{
	// Saved-move replay reaches this same decode as the server. The local pending input is separate.
	TGuardValue<uint8> GroundPathFlags(ActiveGroundPathFlags, 0);
	Super::MoveAutonomous(ClientTimeStamp, DeltaTime, CompressedFlags, NewAccel);
}

void UASCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	ActiveGroundPathFlags = CharacterOwner && CharacterOwner->IsA<AASPlayerCharacter>() && (Flags & GroundPathTurnFlag) != 0
		? Flags & GroundPathFlagMask : 0;
}

bool UASCharacterMovementComponent::CanUseGroundPathSteering() const
{
	return HasValidData() && CharacterOwner->IsA<AASPlayerCharacter>() && MovementMode == MOVE_Walking
		&& CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy && !HasAnimRootMotion() && !HasRootMotionSources()
		&& !bForceMaxAccel && !bUseRVOAvoidance && !IsMoveInputIgnored() && GetMaxAcceleration() > UE_SMALL_NUMBER
		&& GetGravityDirection().Equals(FVector::DownVector);
}

void UASCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
	if ((ActiveGroundPathFlags & GroundPathTurnFlag) != 0 && !bFluid && CanUseGroundPathSteering())
	{
		const FVector Direction = Acceleration.GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
		{
			const double Speed = Velocity.Size2D();
			Velocity.X = Direction.X * Speed;
			Velocity.Y = Direction.Y * Speed;
		}
	}
	Super::CalcVelocity(DeltaTime, Friction, bFluid, BrakingDeceleration);
}

void UASCharacterMovementComponent::PhysWalking(float DeltaTime, int32 Iterations)
{
	if ((ActiveGroundPathFlags & GroundPathClampFlag) == 0 || GroundPathWaypointMove || !CanUseGroundPathSteering())
	{
		Super::PhysWalking(DeltaTime, Iterations);
		return;
	}

	const float EffectiveMaxAcceleration = GetMaxAcceleration();
	const FVector Direction = Acceleration.GetSafeNormal2D();
	if (EffectiveMaxAcceleration <= UE_SMALL_NUMBER || Direction.IsNearlyZero())
	{
		Super::PhysWalking(DeltaTime, Iterations);
		return;
	}

	const double Distance = GroundPathWaypointEncodingDistance * FMath::Clamp(Acceleration.Size2D() / EffectiveMaxAcceleration, 0.0, 1.0);
	const FVector Start = UpdatedComponent->GetComponentLocation();
	FGroundPathWaypointMove WaypointMove{Distance};
	TGuardValue<FGroundPathWaypointMove*> ScopedWaypointMove(GroundPathWaypointMove, &WaypointMove);
	TGuardValue<FVector> ScopedAcceleration(Acceleration, Direction * EffectiveMaxAcceleration);
	TGuardValue<float> ScopedAnalogInput(AnalogInputModifier, 1.0f);
	Super::PhysWalking(DeltaTime, Iterations);

	// Walking computes velocity from the shortened displacement. Only a clean arrival at the cap
	// carries the original speed into the next path segment. Collision and ledge handling keep priority.
	if (WaypointMove.bReachedWaypoint && !WaypointMove.bBlocked && !bJustTeleported && CanUseGroundPathSteering()
		&& FVector::DistSquared2D(UpdatedComponent->GetComponentLocation() - Start, Direction * Distance)
			<= FMath::Square(GroundPathPositionTolerance))
	{
		Velocity = WaypointMove.CarryVelocity;
	}
}

void UASCharacterMovementComponent::MoveAlongFloor(const FVector& InVelocity, float DeltaSeconds,
	FStepDownResult* OutStepDownResult)
{
	if (!GroundPathWaypointMove || !CanUseGroundPathSteering())
	{
		Super::MoveAlongFloor(InVelocity, DeltaSeconds, OutStepDownResult);
		return;
	}
	FGroundPathWaypointMove& WaypointMove = *GroundPathWaypointMove;
	if (WaypointMove.bReachedWaypoint)
	{
		return;
	}

	const double RequestedDistance = InVelocity.Size2D() * DeltaSeconds;
	if (RequestedDistance <= UE_SMALL_NUMBER)
	{
		Super::MoveAlongFloor(InVelocity, DeltaSeconds, OutStepDownResult);
		return;
	}
	const FVector Start = UpdatedComponent->GetComponentLocation();
	const bool bAtCap = RequestedDistance >= WaypointMove.RemainingDistance;
	const double StepDistance = FMath::Min(RequestedDistance, WaypointMove.RemainingDistance);
	Super::MoveAlongFloor(InVelocity * (StepDistance / RequestedDistance), DeltaSeconds, OutStepDownResult);
	if (!HasValidData())
	{
		return;
	}
	const FVector Delta = UpdatedComponent->GetComponentLocation() - Start;
	const FVector Expected = InVelocity.GetSafeNormal2D() * StepDistance;
	const bool bCleanStep = FVector::DistSquared2D(Delta, Expected) <= FMath::Square(GroundPathPositionTolerance);
	WaypointMove.bBlocked |= !bCleanStep;
	WaypointMove.RemainingDistance = FMath::Max(0.0, WaypointMove.RemainingDistance - Delta.Size2D());
	WaypointMove.bReachedWaypoint = (bAtCap && bCleanStep) || WaypointMove.RemainingDistance <= UE_SMALL_NUMBER;
	if (WaypointMove.bReachedWaypoint)
	{
		WaypointMove.CarryVelocity = InVelocity;
	}
}

bool UASCharacterMovementComponent::MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation,
	const bool bSweep, FHitResult* OutHit, const ETeleportType Teleport)
{
	if (Teleport != ETeleportType::None || !HasValidData() || !IsMovingOnGround()
		|| CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy || HasAnimRootMotion() || HasRootMotionSources())
	{
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweep, OutHit, Teleport);
	}

	const FVector MoveDelta = ConstrainDirectionToPlane(Delta);
	const bool bSweepBody = bSweep || MovementMode == MOVE_NavWalking;
	const auto MoveAndReport = [&]()
	{
		const FVector StartLocation = UpdatedComponent->GetComponentLocation();
		const bool bMoved = Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweepBody, OutHit, Teleport);
		HandleGroundStepHit(StartLocation, MoveDelta, OutHit);
		return bMoved;
	};
	UWorld* World = GetWorld();
	const auto* Monsters = World ? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	if (!bSweepBody || !Monsters || UpdatedComponent != Capsule || !CharacterOwner->GetActorEnableCollision()
		|| !Capsule->IsQueryCollisionEnabled() || Capsule->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block
		|| MoveDelta.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		return MoveAndReport();
	}

	const FVector Start = Capsule->GetComponentLocation();
	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const ASMassMonsterBodyCollision::FBody CharacterBody{Start - FVector(0.0, 0.0, HalfHeight),
		Radius, HalfHeight * 2.0f};
	double ContactTime = 1.0;
	FVector ContactNormal;
	if (!Monsters->FindBodyContact(CharacterBody, MoveDelta, ContactTime, ContactNormal))
	{
		return MoveAndReport();
	}

	FHitResult WorldHit(1.0f);
	const bool bMoved = Super::MoveUpdatedComponentImpl(MoveDelta * ContactTime, NewRotation,
		true, OutHit ? &WorldHit : nullptr, Teleport);
	if (OutHit)
	{
		if (WorldHit.bBlockingHit)
		{
			*OutHit = WorldHit;
			OutHit->Time *= static_cast<float>(ContactTime);
		}
		else
		{
			*OutHit = FHitResult(static_cast<float>(ContactTime));
			OutHit->bBlockingHit = true;
			OutHit->Item = MassBodyHitItem;
			OutHit->Normal = OutHit->ImpactNormal = ContactNormal;
			OutHit->Location = Start + MoveDelta * ContactTime;
			OutHit->ImpactPoint = OutHit->Location - ContactNormal * Radius;
			OutHit->Distance = static_cast<float>(MoveDelta.Size() * ContactTime);
		}
		OutHit->TraceStart = Start;
		OutHit->TraceEnd = Start + MoveDelta;
	}
	HandleGroundStepHit(Start, MoveDelta, OutHit);
	return bMoved;
}

void UASCharacterMovementComponent::HandleGroundStepHit(const FVector& Start, const FVector& RequestedDelta,
	const FHitResult* Hit)
{
	if (!Hit || !Hit->bBlockingHit || RequestedDelta.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		return;
	}
	if (GroundPathWaypointMove)
	{
		GroundPathWaypointMove->bBlocked = true;
	}
	if (!ASPlayerGroundMoveNavigation::IsDiagnosticsEnabled())
	{
		return;
	}
	const auto* Following = Cast<UASPlayerGroundPathFollowingComponent>(GetPathFollowingAgent());
	const uint32 ClickId = Following ? Following->GetActiveDebugClickId() : 0;
	const UWorld* World = GetWorld();
	if (!ClickId || !World)
	{
		return;
	}

	const double Now = World->GetTimeSeconds();
	UPrimitiveComponent* HitComponent = Hit->GetComponent();
	if (ClickId == LastLoggedGroundClickId && HitComponent == LastGroundCollisionComponent.Get()
		&& Now - LastGroundCollisionLogTime < 0.2)
	{
		return;
	}
	LastLoggedGroundClickId = ClickId;
	LastGroundCollisionComponent = HitComponent;
	LastGroundCollisionLogTime = Now;
	const FVector ActualDelta = UpdatedComponent ? UpdatedComponent->GetComponentLocation() - Start : FVector::ZeroVector;
	UE_LOG(LogASGroundMoveNavigation, Log,
		TEXT("click=%u physical_hit request=%u pawn=%s kind=%s actor=%s component=%s start=%s requested=%s actual=%s impact=%s normal=%s hitTime=%.3f startPenetrating=%d depth=%.2f walkable=%d"),
		ClickId, Following->GetCurrentRequestId().GetID(), *GetNameSafe(CharacterOwner),
		Hit->Item == MassBodyHitItem ? TEXT("mass_body") : TEXT("world"), *GetPathNameSafe(Hit->GetActor()),
		*GetNameSafe(HitComponent), *Start.ToCompactString(), *RequestedDelta.ToCompactString(),
		*ActualDelta.ToCompactString(), *Hit->ImpactPoint.ToCompactString(), *Hit->ImpactNormal.ToCompactString(),
		Hit->Time, Hit->bStartPenetrating, Hit->PenetrationDepth, IsWalkable(*Hit));
}

bool UASCharacterMovementComponent::CanStepUp(const FHitResult& Hit) const
{
	return Hit.Item != MassBodyHitItem && Super::CanStepUp(Hit);
}
