#include "Skills/ASSkillFX.h"

#include "AbilitySystemComponent.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "GameplayEffect.h"
#include "GameplayPrediction.h"
#include "Skills/ASSkillAbility.h"
#include "Skills/ASSkillTags.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

UFXSystemComponent* ASSkillFX::SpawnAtLocation(const UObject* WorldContext, UFXSystemAsset* Asset,
	const FVector& Location, const FRotator& Rotation, const FVector& Scale)
{
	if (!WorldContext || !Asset)
	{
		return nullptr;
	}

	if (UNiagaraSystem* NiagaraSystem = Cast<UNiagaraSystem>(Asset))
	{
		return UNiagaraFunctionLibrary::SpawnSystemAtLocation(WorldContext, NiagaraSystem, Location, Rotation, Scale);
	}

	//Cascade (구형 파티클)
	if (UParticleSystem* ParticleSystem = Cast<UParticleSystem>(Asset))
	{
		return UGameplayStatics::SpawnEmitterAtLocation(WorldContext, ParticleSystem, Location, Rotation, Scale);
	}

	return nullptr;
}

void ASSkillFX::PlayHitFeedback(const TConstArrayView<FGameplayEffectSpecHandle> EffectSpecs,
	const FASCombatApplyResult& Result, const FVector& Location)
{
	if (!Result.HasAnyHit())
	{
		return;
	}

	for (const FGameplayEffectSpecHandle& Spec : EffectSpecs)
	{
		if (!Spec.IsValid())
		{
			continue;
		}

		//피해 Spec을 만든 스킬 (투사체·장판이 들고 다니는 Spec도 스킬 정보가 그대로 남아 있음)
		//인스턴스 우선 (쇼크타임 단계별 사운드처럼 발동 상태에 따라 바뀌는 경우), 없으면 CDO
		const FGameplayEffectContextHandle& Context = Spec.Data->GetEffectContext();
		const UASSkillAbility* Skill = Cast<UASSkillAbility>(Context.GetAbilityInstance_NotReplicated());
		if (!Skill)
		{
			Skill = Cast<UASSkillAbility>(Context.GetAbility());
		}
		if (!Skill)
		{
			continue;
		}

		USoundBase* Sound = Skill->GetHitSound();
		UFXSystemAsset* FX = Skill->GetHitFX();
		if (!Sound && !FX)
		{
			return;
		}

		UAbilitySystemComponent* SourceASC = Context.GetOriginalInstigatorAbilitySystemComponent();
		if (!SourceASC || !SourceASC->IsOwnerActorAuthoritative())
		{
			return;
		}

		FGameplayCueParameters CueParams;
		CueParams.Location = Location;
		CueParams.Instigator = SourceASC->GetAvatarActor();
		CueParams.EffectCauser = SourceASC->GetAvatarActor();

		//다른 스킬 발동 중(그 스킬의 예측 키 안)에 판정이 나와도 시전자 화면에서 빠지지 않게 예측 키를 비움
		FScopedPredictionWindow NoPrediction(SourceASC, FPredictionKey(), false);

		if (Sound)
		{
			CueParams.SourceObject = Sound;
			CueParams.RawMagnitude = Skill->GetHitSoundVolume();
			SourceASC->ExecuteGameplayCue(ASGameplayTags::GameplayCue_Skill_HitSound, CueParams);
		}

		if (FX)
		{
			CueParams.SourceObject = FX;
			CueParams.RawMagnitude = Skill->GetHitFXScale();
			SourceASC->ExecuteGameplayCue(ASGameplayTags::GameplayCue_Skill_HitFX, CueParams);
		}
		return;
	}
}
