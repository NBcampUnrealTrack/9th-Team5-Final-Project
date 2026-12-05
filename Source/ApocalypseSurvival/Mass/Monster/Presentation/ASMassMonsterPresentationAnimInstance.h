#pragma once

#include "Animation/AnimInstance.h"
#include "ASMassMonsterPresentationAnimInstance.generated.h"

class UAnimSequence;
struct FASMassMonsterPresentationAnimInstanceProxy;

/** Evaluates the same two samples and blend weight used by the Mass VAT representation. */
UCLASS(Transient, NotBlueprintable)
class UASMassMonsterPresentationAnimInstance final : public UAnimInstance
{
	GENERATED_BODY()

public:
	void SetPose(UAnimSequence* InAnimation, float InTime, UAnimSequence* InPreviousAnimation,
		float InPreviousTime, float InPreviousWeight);
#if WITH_DEV_AUTOMATION_TESTS
	const UAnimSequence* GetPoseAnimation() const;
	float GetPoseTime() const { return Time; }
#endif

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;

private:
	friend struct FASMassMonsterPresentationAnimInstanceProxy;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Animation;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> PreviousAnimation;

	float Time = 0.0f;
	float PreviousTime = 0.0f;
	float PreviousWeight = 0.0f;
};
