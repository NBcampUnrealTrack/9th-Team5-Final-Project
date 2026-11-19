#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ASHumanoidBossAnimInstance.generated.h"

UCLASS(Transient, Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	UPROPERTY(BlueprintReadOnly, Category = "Movement")
	float GroundSpeed = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = "Phase")
	bool bTwoHanded = false;
	UPROPERTY(BlueprintReadOnly, Category = "Phase")
	bool bGuarding = false;
	UPROPERTY(BlueprintReadOnly, Category = "Movement")
	float MoveDirection = 0.0f;
};
