#include "Characters/ASCharacterMovementComponent.h"

#include "Components/CapsuleComponent.h"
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
	UWorld* World = GetWorld();
	const auto* Monsters = World ? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
	const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
	if (!bSweepBody || !Monsters || UpdatedComponent != Capsule || !CharacterOwner->GetActorEnableCollision()
		|| !Capsule->IsQueryCollisionEnabled() || Capsule->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block
		|| MoveDelta.SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweepBody, OutHit, Teleport);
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
		return Super::MoveUpdatedComponentImpl(Delta, NewRotation, bSweepBody, OutHit, Teleport);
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
	return bMoved;
}

bool UASCharacterMovementComponent::CanStepUp(const FHitResult& Hit) const
{
	return Hit.Item != MassBodyHitItem && Super::CanStepUp(Hit);
}
