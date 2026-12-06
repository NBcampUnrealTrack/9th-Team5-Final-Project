#include "GAS/Characters/Enemies/Abilities/ASZombieBruteSlamAbility.h"

#include "Animation/AnimMontage.h"
#include "Characters/Enemy/ZombieElite/ASZombieBruteCharacter.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
	template <typename ConfigType>
	const ConfigType* FindBrutePatternConfig(const AASZombieBruteCharacter* Brute, const FGameplayAbilitySpec* Spec,
		FASMonsterPatternEntry& OutEntry)
	{
		const UASMonsterDefinition* Definition = Brute ? Brute->GetMonsterDefinition() : nullptr;
		if (Definition && Definition->PatternSet && Spec)
		{
			for (const FGameplayTag& Tag : Spec->GetDynamicSpecSourceTags())
			{
				if (Definition->PatternSet->ResolvePatternConfig(Tag, OutEntry) && OutEntry.bEnabled)
				{
					if (const ConfigType* Config = OutEntry.RuntimeConfig.GetPtr<ConfigType>())
					{
						return Config;
					}
				}
			}
		}
		return nullptr;
	}
}

UASZombieBruteSlamAbility::UASZombieBruteSlamAbility()
{
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
}

void UASZombieBruteSlamAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	SetCurrentActorInfo(Handle, ActorInfo);
	FASMonsterPatternEntry Entry;
	const auto* Config = FindBrutePatternConfig<FASZombieBruteSlamConfig>(
		Cast<AASZombieBruteCharacter>(GetOwnerCharacter()), GetCurrentAbilitySpec(), Entry);
	if (!HasSkillAuthority() || !Config || !Config->DamageEffectClass)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	ActiveConfig = *Config;
	WindupDuration = ActiveConfig.WindupTime;
	AttackIndicatorClass = ActiveConfig.IndicatorClass;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

bool UASZombieBruteSlamAbility::GetWindupTelegraph(FASHumanoidBossTelegraph& OutTelegraph) const
{
	const ACharacter* Monster = GetOwnerCharacter();
	OutTelegraph.Shape = EASMonsterAttackIndicatorShape::Circle;
	OutTelegraph.Origin = Monster->GetActorLocation();
	OutTelegraph.Direction = Monster->GetActorForwardVector();
	OutTelegraph.Radius = ActiveConfig.Radius;
	return true;
}

void UASZombieBruteSlamAbility::StartWindupPresentation()
{
	if (UAnimMontage* Montage = ActiveConfig.Montage.Get())
	{
		const float Duration = ActiveConfig.WindupTime + ActiveConfig.RecoveryTime;
		PlayPresentationMontage(Montage, Montage->GetPlayLength() / (Duration * FMath::Max(Montage->RateScale, UE_SMALL_NUMBER)));
	}
	ExecutePresentationCue(ActiveConfig.CueTag, FGameplayCueParameters());
}

bool UASZombieBruteSlamAbility::ExecuteTelegraphedPattern()
{
	AASZombieBruteCharacter* Monster = Cast<AASZombieBruteCharacter>(GetOwnerCharacter());
	if (!IsValid(Monster))
	{
		return true;
	}
	Monster->PlaySlamShake(Monster->GetActorLocation());
	auto* Targets = Monster->GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	const FGameplayEffectSpecHandle Damage = MakeOutgoingGameplayEffectSpec(ActiveConfig.DamageEffectClass, GetAbilityLevel());
	if (Targets && Damage.IsValid())
	{
		Damage.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -ActiveConfig.Damage);
		FASCombatTargetQuery Query;
		Query.SearchOrigin = Monster->GetActorLocation();
		Query.SearchRadius = ActiveConfig.Radius;
		Query.Shape = EASCombatTargetShape::Radius;
		Query.Domain = EASCombatTargetDomain::ActorOnly;
		Query.Instigator = Monster;
		Query.bCanHitPlayers = true;
		Query.bBroadphaseFromInstigatorFeet = true;
		const FGameplayEffectSpecHandle Effects[] = {Damage};
		const FASCombatApplyResult Result = Targets->ResolveAndApply(Query, MakeArrayView(Effects));
		UE_LOG(LogTemp, Display, TEXT("[ZombieBrute] Slam Windup=%.2f Radius=%.0f Damage=%.0f Hits=%d"),
			ActiveConfig.WindupTime, ActiveConfig.Radius, ActiveConfig.Damage, Result.GetTotalHitCount());
	}

	if (ActiveConfig.RecoveryTime <= 0.0f)
	{
		return true;
	}
	Monster->GetWorldTimerManager().SetTimer(RecoveryTimer, this, &ThisClass::FinishRecovery,
		ActiveConfig.RecoveryTime, false);
	return false;
}

void UASZombieBruteSlamAbility::EndPattern(bool bWasCancelled)
{
	if (ACharacter* Monster = GetOwnerCharacter())
	{
		Monster->GetWorldTimerManager().ClearTimer(RecoveryTimer);
	}
}

void UASZombieBruteSlamAbility::FinishRecovery()
{
	FinishPattern(false);
}
