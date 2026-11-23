#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "ASCharacterMovementComponent.generated.h"

UCLASS()
class APOCALYPSESURVIVAL_API UASCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

protected:
	virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& NewRotation, bool bSweep,
		FHitResult* OutHit, ETeleportType Teleport) override;
	virtual bool CanStepUp(const FHitResult& Hit) const override;
};
