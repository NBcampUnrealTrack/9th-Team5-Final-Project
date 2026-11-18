#include "Core/Combat/ASElementStatusLibrary.h"

#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"

// 연결용 기본 구현: 모든 함수가 "효과 없음"을 돌려준다. 실제 규칙은 이 파일 안에서만 채운다.

FASCombatImpactContext UASElementStatusLibrary::ResolveElementImpact(const FASCombatImpactContext& BaseContext,
	const EASStaggerResistance TargetResistance, const bool bTargetIsPlayer)
{
	return BaseContext;
}

void UASElementStatusLibrary::ApplyElementStatusToActor(AActor* Target, AActor* Instigator, const EASElement Element)
{
}

void UASElementStatusLibrary::HandleDamageEffectExecuted(const FGameplayEffectSpec& DamageSpec, AActor* TargetAvatar)
{
}

float UASElementStatusLibrary::GetDamageTakenMultiplier(const UAbilitySystemComponent* TargetASC)
{
	return 1.0f;
}

float UASElementStatusLibrary::GetDamageDealtMultiplier(const UAbilitySystemComponent* SourceASC)
{
	return 1.0f;
}

void UASElementStatusLibrary::ApplyElementStatusToMass(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
	const EASElement Element, const EASStaggerResistance Resistance, const double CurrentTimeSeconds)
{
}

float UASElementStatusLibrary::GetMassDamageTakenMultiplier(FMassEntityManager& EntityManager,
	const FMassEntityHandle& Entity, const double CurrentTimeSeconds)
{
	return 1.0f;
}

float UASElementStatusLibrary::GetMassDamageDealtMultiplier(const FMassExecutionContext& Context,
	const FMassEntityHandle& Entity, const double CurrentTimeSeconds)
{
	return 1.0f;
}