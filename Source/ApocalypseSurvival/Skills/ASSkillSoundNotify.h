#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "ASSkillSoundNotify.generated.h"

class USoundAttenuation;
class USoundBase;

/*
 * 스킬 몽타주용 사운드 노티파이 (시전음·휘두름 소리 등, 맞든 안 맞든 남)
 * 사운드 매니저(UASSoundSubsystem)로 재생해서 효과음 볼륨 설정·동시 재생 제한이 적용됨
 * 몽타주는 모든 화면에서 재생되므로 네트워크 처리 없이 각 화면에서 직접 재생
 * 맞았을 때만 나는 타격음은 스킬 BP의 Hit Sound 사용
 */
UCLASS(meta = (DisplayName = "AS Play Skill Sound"))
class APOCALYPSESURVIVAL_API UASSkillSoundNotify : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill|Sound")
	TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill|Sound", meta = (ClampMin = "0.0"))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill|Sound", meta = (ClampMin = "0.01"))
	float PitchMultiplier = 1.0f;

	//비우면 사운드 에셋에 지정된 Attenuation 사용
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill|Sound")
	TObjectPtr<USoundAttenuation> Attenuation;

	//재생 위치 소켓 (비우면 메시 위치 = 발밑)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AS|Skill|Sound")
	FName SocketName;
};
