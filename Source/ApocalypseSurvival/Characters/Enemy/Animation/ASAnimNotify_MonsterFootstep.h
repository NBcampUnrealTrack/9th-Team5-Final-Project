#pragma once

#include "Animation/AnimNotifies/AnimNotify.h"
#include "GameplayTagContainer.h"
#include "ASAnimNotify_MonsterFootstep.generated.h"

/**
 * Footstep at the frame a group of feet lands. Runs on every machine that evaluates the animation, so no RPC.
 * Plays the owner's audio profile tag sound; monsters whose profile lacks the tag stay silent.
 */
UCLASS(meta = (DisplayName = "Monster Footstep"))
class APOCALYPSESURVIVAL_API UASAnimNotify_MonsterFootstep : public UAnimNotify
{
	GENERATED_BODY()

public:
	UASAnimNotify_MonsterFootstep();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
		const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** Tag looked up in the owner's audio profile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Audio")
	FGameplayTag AudioTag;
};
