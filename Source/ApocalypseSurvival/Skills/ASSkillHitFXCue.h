#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "ASSkillHitFXCue.generated.h"

/*
 * 스킬 공용 적중 이펙트 큐 (GameplayCue.Skill.HitFX)
 * ASSkillFX::PlayHitFeedback이 서버에서 실행 → 각 화면에서 Source Object의 이펙트를 Location에 터뜨림 (Raw Magnitude = 크기)
 * 에디터에서 이 클래스를 부모로 BP 하나만 /Game/ApocalypseSurvival/GAS/GameplayCues 안에 만들고, BP의 Gameplay Cue Tag에 GameplayCue.Skill.HitFX 지정
 * (C++ 기본값으로 태그를 넣으면 BP가 부모와 같은 태그라서 엔진이 큐 이름(GameplayCueName)을 비워 큐를 못 찾음)
 */
UCLASS(meta = (DisplayName = "AS Skill Hit FX Cue"))
class APOCALYPSESURVIVAL_API UASSkillHitFXCue : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;
};
