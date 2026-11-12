#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "GameplayTagContainer.h"
#include "ASSkillEventNotify.generated.h"

//몽타주 타격 타이밍에 스킬 이벤트를 보냄
UCLASS(meta = (DisplayName = "AS Skill Event"))
class APOCALYPSESURVIVAL_API UASSkillEventNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	UASSkillEventNotify();

	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

	/** Montage 기반 Gameplay가 Notify 시각을 동일한 실행 기준으로 사용할 때 조회한다. */
	const FGameplayTag& GetEventTag() const { return EventTag; }

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill", meta = (Categories = "Event"))
	FGameplayTag EventTag;
};
