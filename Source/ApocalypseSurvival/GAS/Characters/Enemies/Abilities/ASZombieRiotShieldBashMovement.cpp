#include "GAS/Characters/Enemies/Abilities/ASZombieRiotShieldBashMovement.h"

#include "Characters/Enemy/ZombieElite/ASZombieRiotCharacter.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogASZombieRiotShieldBashMovement, Log, All);

namespace
{
	struct FDashPath
	{
		FVector Delta = FVector::ZeroVector;
		FHitResult Hit;
		const TCHAR* Blocker = TEXT("None");
	};

	FVector GetDashDelta(const FVector& Direction, const double Distance)
	{
		return Direction.GetSafeNormal2D() * FMath::Max(0.0, Distance);
	}

	bool IsInitialSupportContact(const UCharacterMovementComponent& Movement, const FHitResult& Hit)
	{
		if (!Hit.bBlockingHit || Hit.Time > UE_KINDA_SMALL_NUMBER || Cast<ACharacter>(Hit.GetActor()))
		{
			return false;
		}
		// IsWalkable normally rejects initial penetration before checking the surface's slope.
		FHitResult Surface = Hit;
		Surface.bStartPenetrating = false;
		return Movement.IsWalkable(Surface);
	}

	FDashPath ClipDashDelta(const AASZombieRiotCharacter& Monster, const FVector& Delta)
	{
		FDashPath Path;
		const UWorld* World = Monster.GetWorld();
		const UCapsuleComponent* Capsule = Monster.GetCapsuleComponent();
		const UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
		if (!World || !Capsule || !Movement || Movement->UpdatedComponent != Capsule || !Monster.GetActorEnableCollision()
			|| !Capsule->IsQueryCollisionEnabled())
		{
			Path.Blocker = TEXT("InvalidMovement");
			return Path;
		}
		if (Delta.IsNearlyZero())
		{
			return Path;
		}

		// Probe past a short step so each step preserves the same clearance as a full-distance preview.
		const double Clearance = UCharacterMovementComponent::MIN_FLOOR_DIST;
		const double Length = Delta.Size();
		const double ProbeLength = Length + Clearance;
		const FVector ProbeDelta = Delta * (ProbeLength / Length);
		const FVector Start = Capsule->GetComponentLocation();
		const FVector End = Start + ProbeDelta;
		const FQuat Rotation = Capsule->GetComponentQuat();
		const FCollisionShape Shape = Capsule->GetCollisionShape();
		FCollisionQueryParams Query(SCENE_QUERY_STAT(RiotShieldBashDash), false, &Monster);
		FCollisionResponseParams Response;
		Capsule->InitSweepCollisionParams(Query, Response);
		FHitResult WorldHit;
		bool bBlocked = World->SweepSingleByChannel(WorldHit, Start, End, Rotation, Capsule->GetCollisionObjectType(),
			Shape, Query, Response);
		if (bBlocked && IsInitialSupportContact(*Movement, WorldHit))
		{
			// Remove only the initial floor contact from the probe. Preserve its width, upper extent and collision responses.
			const float Radius = Capsule->GetScaledCapsuleRadius();
			const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			const float Trim = FMath::Min(HalfHeight - Radius,
				(WorldHit.PenetrationDepth + UCharacterMovementComponent::MAX_FLOOR_DIST) * 0.5f);
			const FVector Raise = -Movement->GetGravityDirection() * Trim;
			WorldHit = FHitResult();
			bBlocked = World->SweepSingleByChannel(WorldHit, Start + Raise, End + Raise,
				Rotation, Capsule->GetCollisionObjectType(), FCollisionShape::MakeCapsule(Radius, HalfHeight - Trim), Query, Response);
		}
		double ContactTime = bBlocked ? WorldHit.Time : 1.0;
		if (bBlocked)
		{
			Path.Hit = WorldHit;
			Path.Blocker = TEXT("World");
		}

		// Character bodies stop the shove even when their normal movement response is overlap.
		TArray<FHitResult> PawnHits;
		const FCollisionObjectQueryParams PawnObjects(ECC_Pawn);
		World->SweepMultiByObjectType(PawnHits, Start, End, Rotation, PawnObjects, Shape, Query);
		for (const FHitResult& Hit : PawnHits)
		{
			const ACharacter* Character = Cast<ACharacter>(Hit.GetActor());
			if (Character && Hit.GetComponent() == Character->GetCapsuleComponent() && Hit.Time <= ContactTime)
			{
				ContactTime = Hit.Time;
				bBlocked = true;
				Path.Hit = Hit;
				Path.Blocker = TEXT("Character");
			}
		}

		if (const auto* Monsters = World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>())
		{
			const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
			const ASMassMonsterBodyCollision::FBody Body{Start - FVector::UpVector * HalfHeight,
				Capsule->GetScaledCapsuleRadius(), HalfHeight * 2.0f};
			FVector ContactNormal;
			if (Monsters->FindBodyContact(Body, ProbeDelta, ContactTime, ContactNormal))
			{
				bBlocked = true;
				Path.Hit = FHitResult(static_cast<float>(ContactTime));
				Path.Hit.ImpactNormal = ContactNormal;
				Path.Blocker = TEXT("Mass");
			}
		}

		// Use the movement clearance so the exact contact point is not retracted by the actual sweep.
		const double AllowedLength = bBlocked
			? FMath::Clamp(ProbeLength * ContactTime - Clearance, 0.0, Length) : Length;
		Path.Delta = Delta * (AllowedLength / Length);
		return Path;
	}

	void LogUnmovedStep(const AASZombieRiotCharacter& Monster, const TCHAR* Blocker,
		const FHitResult& Hit, const FVector& Requested, const FVector& Allowed)
	{
		const UCharacterMovementComponent* Movement = Monster.GetCharacterMovement();
		UE_LOG(LogASZombieRiotShieldBashMovement, Display,
			TEXT("[ZombieRiot][DashBlockedAtStart] Actor=%s Source=%s HitActor=%s Component=%s Time=%.5f Penetrating=%d Depth=%.4f Normal=%s Requested=%.3f Allowed=%.3f Collision=%d Updated=%s"),
			*Monster.GetName(), Blocker, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.Time,
			Hit.bStartPenetrating, Hit.PenetrationDepth, *Hit.ImpactNormal.ToCompactString(), Requested.Size2D(), Allowed.Size2D(),
			Monster.GetActorEnableCollision(), *GetNameSafe(Movement ? Movement->UpdatedComponent.Get() : nullptr));
	}
}

FVector ASZombieRiotShieldBashMovement::FindDashEndpoint(const AASZombieRiotCharacter& Monster, const FVector& Direction,
	const double Distance)
{
	return Monster.GetActorLocation() + ClipDashDelta(Monster, GetDashDelta(Direction, Distance)).Delta;
}

bool ASZombieRiotShieldBashMovement::StepDash(AASZombieRiotCharacter& Monster, const FVector& Direction, const double Distance)
{
	const FVector Delta = GetDashDelta(Direction, Distance);
	if (Delta.IsNearlyZero())
	{
		return false;
	}

	const FDashPath Path = ClipDashDelta(Monster, Delta);
	if (Path.Delta.IsNearlyZero())
	{
		LogUnmovedStep(Monster, Path.Blocker, Path.Hit, Delta, Path.Delta);
		return true;
	}

	UCharacterMovementComponent& Movement = *Monster.GetCharacterMovement();
	const FVector Start = Monster.GetActorLocation();
	const FQuat Rotation = Monster.GetActorQuat();
	FHitResult Hit;
	Movement.MoveUpdatedComponent(Path.Delta, Rotation, true, &Hit);
	if (Hit.bStartPenetrating && IsInitialSupportContact(Movement, Hit))
	{
		// SafeMove can lift the capsule out of a shallow floor overlap without sliding along other obstacles.
		Movement.SafeMoveUpdatedComponent(Path.Delta, Rotation, true, Hit);
	}

	const FVector End = Monster.GetActorLocation();
	if (FVector::DistSquared2D(Start, End) <= FMath::Square(UE_KINDA_SMALL_NUMBER))
	{
		LogUnmovedStep(Monster, TEXT("MovementSweep"), Hit, Delta, Path.Delta);
	}
	return Hit.bBlockingHit || FVector::DistSquared2D(Start + Delta, End) > FMath::Square(UE_KINDA_SMALL_NUMBER);
}
