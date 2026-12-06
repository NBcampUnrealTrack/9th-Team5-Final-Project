#include "GAS/Attributes/ASHealthAttributeSet.h"

#include "GameplayEffectExtension.h"
#include "GAS/ASAbilityTags.h"
#include "Net/UnrealNetwork.h"
#include "Core/Framework/ASGameState.h"
#include "AbilitySystemComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Modules/ASModuleComponent.h"
#include "Characters/Enemy/Components/ASHumanoidBossPhaseComponent.h"
#include "Relics/ASRelicComponent.h"

namespace
{
	//피해 감소율 상한 (완전 무적 방지)
	constexpr float MaxDamageReduction = 0.9f;
}

UASHealthAttributeSet::UASHealthAttributeSet()
{
	// 캐릭터별 데이터가 생기기 전까지 쓰는 임시 기본값이다.
	InitHealth(100.0f);
	InitMaxHealth(100.0f);
	InitDamageReduction(0.0f);
}

void UASHealthAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// COND_None + REPNOTIFY_Always 는 GAS 의 표준 설정이다.
	// 값이 같아도 알림을 받아야 예측이 빗나갔을 때 되돌릴 수 있다.
	DOREPLIFETIME_CONDITION_NOTIFY(UASHealthAttributeSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASHealthAttributeSet, MaxHealth, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UASHealthAttributeSet, DamageReduction, COND_None, REPNOTIFY_Always);
}

void UASHealthAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
	}
	else if (Attribute == GetDamageReductionAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxDamageReduction);
	}
}

bool UASHealthAttributeSet::PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data)
{
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	if (State && State->IsGameEnded() && Data.EvaluatedData.Attribute == GetHealthAttribute()) return false;
	if (!Super::PreGameplayEffectExecute(Data))
	{
		return false;
	}

	//피해(Health 감소)일 때 DamageReduction만큼 줄임 (데드 앵글 등)
	if (Data.EvaluatedData.Attribute == GetHealthAttribute() && Data.EvaluatedData.Magnitude < 0.0f)
	{
		// BP가 피해 효과를 직접 적용해도 무적 태그가 있으면 체력을 깎지 않는다.
		if (Data.Target.HasMatchingGameplayTag(ASGameplayTags::State_Invulnerable))
		{
			return false;
		}

		AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Data.Target.GetAvatarActor());
		if (Player && UASCombatTargetSubsystem::BlocksZombieGrabDamage(*Player, Data.EffectSpec))
		{
			return false;
		}
		if (Player && Player->IsDebugNoDamageEnabled())
		{
			const float AttemptedDamage = -Data.EvaluatedData.Magnitude;
			Data.EvaluatedData.ModifierOp = EGameplayModOp::Additive;
			Data.EvaluatedData.Magnitude = 0.0f;

			// 체력 수정값이 0이면 PostGameplayEffectExecute의 속성 이상 분기를 타지 않는다.
			UASElementStatusLibrary::HandleDamageEffectExecuted(Data.EffectSpec, Player);
			Player->MulticastDebugNoDamageHitReact(AttemptedDamage);
			return true;
		}

		// 공격자 유물 보정 (Actor 대상 피해의 단일 진입점). 자해성 피해는 제외한다.
		if (const UAbilitySystemComponent* SourceASC = Data.EffectSpec.GetEffectContext().GetOriginalInstigatorAbilitySystemComponent())
		{
			if (SourceASC != &Data.Target)
			{
				if (const UASRelicComponent* Relics = UASRelicComponent::FindRelicComponent(SourceASC->GetOwnerActor()))
				{
					Data.EvaluatedData.Magnitude = -Relics->ModifyOutgoingDamage(
						-Data.EvaluatedData.Magnitude, Data.EffectSpec, Data.Target.GetAvatarActor());
				}
			}
		}

		const float Reduction = FMath::Clamp(GetDamageReduction(), 0.0f, MaxDamageReduction);
		Data.EvaluatedData.Magnitude *= (1.0f - Reduction);
		
		// 속성: 표식(받는 피해 증가), 약화(주는 피해 감소)
		Data.EvaluatedData.Magnitude *= UASElementStatusLibrary::GetDamageTakenMultiplier(&Data.Target)
			* UASElementStatusLibrary::GetDamageDealtMultiplier(
				Data.EffectSpec.GetContext().GetInstigatorAbilitySystemComponent());
		if (AActor* Owner = Data.Target.GetOwnerActor())
			if (UASModuleComponent* Modules = Owner->FindComponentByClass<UASModuleComponent>())
				Data.EvaluatedData.Magnitude = -Modules->AbsorbDamage(-Data.EvaluatedData.Magnitude, Data.EffectSpec);
		// 인간형 보스는 전환 지점(기본 50%) 아래로 한 번에 깎이지 않고, 전환 연출이 끝날 때까지 피해를 받지 않는다.
		if (AActor* Owner = Data.Target.GetOwnerActor())
			if (const UASHumanoidBossPhaseComponent* Phase = Owner->FindComponentByClass<UASHumanoidBossPhaseComponent>())
				Data.EvaluatedData.Magnitude = -Phase->ClampIncomingDamage(-Data.EvaluatedData.Magnitude, GetHealth(), GetMaxHealth());
		if (AASMonsterCharacter* Monster = Cast<AASMonsterCharacter>(Data.Target.GetAvatarActor());
			Monster && Monster->HasAuthority() && Data.EvaluatedData.Magnitude < 0.0f)
		{
			Data.EvaluatedData.Magnitude = -Monster->ModifyIncomingDamage(-Data.EvaluatedData.Magnitude, Data.EffectSpec);
		}
	}

	return true;
}

void UASHealthAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	// PreAttributeChange 는 현재값만 막는다. 즉발 효과는 기본값을 직접 바꾸므로
	// 여기서 기본값도 범위 안으로 맞춰야 한다.
	if (Data.EvaluatedData.Attribute == GetHealthAttribute())
	{
		SetHealth(FMath::Clamp(GetHealth(), 0.0f, GetMaxHealth()));
	}
	
	// 속성: Actor 몬스터의 공격이면 그 몬스터 속성의 상태이상을 건다.
	if (Data.EvaluatedData.Attribute == GetHealthAttribute() && Data.EvaluatedData.Magnitude < 0.0f)
	{
		UASElementStatusLibrary::HandleDamageEffectExecuted(Data.EffectSpec, Data.Target.GetAvatarActor());
		if (UAbilitySystemComponent* Source = Data.EffectSpec.GetContext().GetInstigatorAbilitySystemComponent())
			ASCombatEvents::ReportDamageDealt(Source->GetAvatarActor(), Data.Target.GetAvatarActor(), -Data.EvaluatedData.Magnitude);
	}
}

void UASHealthAttributeSet::OnRep_Health(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASHealthAttributeSet, Health, OldValue);
}

void UASHealthAttributeSet::OnRep_MaxHealth(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASHealthAttributeSet, MaxHealth, OldValue);
}

void UASHealthAttributeSet::OnRep_DamageReduction(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UASHealthAttributeSet, DamageReduction, OldValue);
}
