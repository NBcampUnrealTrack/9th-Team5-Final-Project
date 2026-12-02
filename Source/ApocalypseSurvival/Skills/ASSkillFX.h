#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"

class UFXSystemAsset;
class UFXSystemComponent;
struct FASCombatApplyResult;

//스킬 이펙트 재생 도우미 (Niagara·Cascade 둘 다 받음)
namespace ASSkillFX
{
	//위치에 한 번 재생 (끝나면 자동 삭제). 컴포넌트는 월드 소유라 스폰한 액터가 사라져도 남음
	APOCALYPSESURVIVAL_API UFXSystemComponent* SpawnAtLocation(const UObject* WorldContext, UFXSystemAsset* Asset,
		const FVector& Location, const FRotator& Rotation = FRotator::ZeroRotator, const FVector& Scale = FVector::OneVector);

	//스킬 적중 피드백: 맞은 대상이 있으면 피해 Spec을 만든 스킬의 Hit Sound / Hit FX를 모든 화면에서 재생 (서버에서 판정 직후 호출)
	//GameplayCue.Skill.HitSound / GameplayCue.Skill.HitFX 큐로 보냄. 판정 1번당 1번, 스킬 피해가 아니거나 둘 다 비어 있으면 무시
	APOCALYPSESURVIVAL_API void PlayHitFeedback(TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
		const FASCombatApplyResult& Result, const FVector& Location);
}
