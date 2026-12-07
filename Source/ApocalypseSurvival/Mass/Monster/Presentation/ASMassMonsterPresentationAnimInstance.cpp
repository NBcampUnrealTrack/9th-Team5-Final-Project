#include "Mass/Monster/Presentation/ASMassMonsterPresentationAnimInstance.h"

#include "Animation/AnimationPoseData.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "AnimationRuntime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterPresentationAnimInstance)

struct FASMassMonsterPresentationAnimInstanceProxy final : FAnimInstanceProxy
{
	explicit FASMassMonsterPresentationAnimInstanceProxy(UAnimInstance* Instance)
		: FAnimInstanceProxy(Instance)
	{
	}

	virtual void PreEvaluateAnimation(UAnimInstance* InAnimInstance) override
	{
		FAnimInstanceProxy::PreEvaluateAnimation(InAnimInstance);
		const auto& Instance = *CastChecked<UASMassMonsterPresentationAnimInstance>(InAnimInstance);
		Animation = Instance.Animation;
		Time = Instance.Time;
		PreviousAnimation = Instance.PreviousAnimation;
		PreviousTime = Instance.PreviousTime;
		PreviousWeight = Instance.PreviousWeight;
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Animation)
		{
			Output.ResetToRefPose();
			return true;
		}

		FAnimationPoseData PoseData(Output);
		if (PreviousAnimation && PreviousWeight >= 1.0f)
		{
			PreviousAnimation->GetAnimationPose(PoseData, FAnimExtractContext(PreviousTime));
			return true;
		}

		Animation->GetAnimationPose(PoseData, FAnimExtractContext(Time));
		if (PreviousAnimation && PreviousWeight > 0.0f)
		{
			FPoseContext PreviousPose(Output);
			FAnimationPoseData PreviousPoseData(PreviousPose);
			PreviousAnimation->GetAnimationPose(PreviousPoseData, FAnimExtractContext(PreviousTime));
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(PoseData, PreviousPoseData, 1.0f - PreviousWeight);
		}
		return true;
	}

private:
	const UAnimSequence* Animation = nullptr;
	const UAnimSequence* PreviousAnimation = nullptr;
	float Time = 0.0f;
	float PreviousTime = 0.0f;
	float PreviousWeight = 0.0f;
};

void UASMassMonsterPresentationAnimInstance::SetPose(UAnimSequence* InAnimation, const float InTime,
	UAnimSequence* InPreviousAnimation, const float InPreviousTime, const float InPreviousWeight)
{
	Animation = InAnimation;
	Time = InTime;
	PreviousAnimation = InPreviousAnimation;
	PreviousTime = InPreviousTime;
	PreviousWeight = FMath::Clamp(InPreviousWeight, 0.0f, 1.0f);
}

#if WITH_DEV_AUTOMATION_TESTS
const UAnimSequence* UASMassMonsterPresentationAnimInstance::GetPoseAnimation() const
{
	return Animation.Get();
}
#endif

FAnimInstanceProxy* UASMassMonsterPresentationAnimInstance::CreateAnimInstanceProxy()
{
	return new FASMassMonsterPresentationAnimInstanceProxy(this);
}

void UASMassMonsterPresentationAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FASMassMonsterPresentationAnimInstanceProxy*>(InProxy);
}
