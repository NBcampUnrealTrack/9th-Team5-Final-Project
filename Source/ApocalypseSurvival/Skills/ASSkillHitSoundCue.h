#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "ASSkillHitSoundCue.generated.h"

class USoundAttenuation;

/*
 * 스킬 공용 타격음 큐 (GameplayCue.Skill.HitSound)
 * ASSkillFX::PlayHitFeedback이 서버에서 실행 → 각 화면에서 Source Object의 사운드를 Location에 재생 (Raw Magnitude = 볼륨)
 * 에디터에서 이 클래스를 부모로 BP 하나만 /Game/ApocalypseSurvival/GAS/GameplayCues 안에 만들고, BP의 Gameplay Cue Tag에 GameplayCue.Skill.HitSound 지정
 * (C++ 기본값으로 태그를 넣어 두면 BP가 부모와 같은 태그라서 엔진이 큐 이름(GameplayCueName)을 비워 버려 큐를 못 찾음)
 */
UCLASS(meta = (DisplayName = "AS Skill Hit Sound Cue"))
class APOCALYPSESURVIVAL_API UASSkillHitSoundCue : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;

protected:
	//모든 스킬 타격음에 쓸 거리 감쇠 (비우면 사운드 에셋에 지정된 Attenuation)
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Skill|Sound")
	TObjectPtr<USoundAttenuation> Attenuation;
};
