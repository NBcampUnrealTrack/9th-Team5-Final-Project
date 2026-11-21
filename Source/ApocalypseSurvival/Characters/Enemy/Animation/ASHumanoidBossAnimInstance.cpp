#include "Characters/Enemy/Animation/ASHumanoidBossAnimInstance.h"

#include "Animation/AnimMontage.h"
#include "GameFramework/Pawn.h"
#include "Components/SkeletalMeshComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"

void UASHumanoidBossAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const APawn* Pawn = TryGetPawnOwner();
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	// Larger bodies need a slower cycle at the same world-space movement speed.
	const float BodyScale = Mesh ? FMath::Max(0.01f, Mesh->GetComponentScale().Z) : 1.0f;
	GroundSpeed = Pawn ? Pawn->GetVelocity().Size2D() / BodyScale : 0.0f;
	const auto* Phase = Pawn ? Pawn->FindComponentByClass<UASHumanoidBossPhaseComponent>() : nullptr;
	bTwoHanded = Phase && Phase->IsTwoHanded();
	if (Phase && Phase->GetStage() == EASHumanoidBossStage::Transition)
	{
		// The grip montage ends in a two-hand pose; blend out into the two-hand base instead of
		// snapping back to one hand until the stage flips after the full montage length.
		const UAnimMontage* Montage = Phase->TransitionMontage;
		const FAnimMontageInstance* Instance = Montage ? GetActiveInstanceForMontage(Montage) : nullptr;
		bTwoHanded = !Instance || Instance->GetPosition() >= Montage->GetPlayLength() - Montage->BlendOut.GetBlendTime();
	}
	bGuarding = Phase && Phase->IsGuarding();
	MoveDirection = Pawn ? FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Pawn->GetVelocity(), Pawn->GetActorRightVector()), FVector::DotProduct(Pawn->GetVelocity(), Pawn->GetActorForwardVector()))) : 0.0f;
}
