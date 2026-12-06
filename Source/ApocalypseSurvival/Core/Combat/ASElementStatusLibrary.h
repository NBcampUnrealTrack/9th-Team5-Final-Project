#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ASElementStatusLibrary.generated.h"

class AActor;
class AASMonsterCharacter;
class UAbilitySystemComponent;
struct FGameplayEffectSpec;
struct FMassEntityManager;
struct FMassEntityHandle;
struct FMassExecutionContext;

/**
 * 속성 상태이상의 진입점. 다른 시스템은 이 함수만 호출하고, 상태이상 규칙은 이 파일 안에서만 바꾼다.
 * 불 = 화상, 얼음 = 빙결, 대지 = 넉백·넘어뜨림, 빛 = 표식(받는 피해 증가), 어둠 = 약화(주는 피해 감소)
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementStatusLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** 속성에 따라 경직·넉백 의도를 보정한 ImpactContext. 하드 CC는 Normal 저항 대상과 플레이어(짧게)에만 적용한다. */
	static FASCombatImpactContext ResolveElementImpact(const FASCombatImpactContext& BaseContext,
		EASStaggerResistance TargetResistance, bool bTargetIsPlayer);

	/** 피해를 받은 Actor(플레이어·Actor 몬스터)에 속성 상태이상을 건다. 서버에서만 동작한다. */
	UFUNCTION(BlueprintCallable, Category = "Combat|Element")
	static void ApplyElementStatusToActor(AActor* Target, AActor* Instigator, EASElement Element);
	static void ApplyMassMonsterElementStatusToActor(AActor* Target, AActor* DamageCauser, EASElement Element);
	static void ApplyAmmoSlowToActor(AASMonsterCharacter& Target, const FASAmmoMonsterControl& Control);

	/** GAS 피해가 적용된 직후 호출한다. 공격자가 속성을 가진 Actor 몬스터면 대상에게 상태이상을 건다. */
	static void HandleDamageEffectExecuted(const FGameplayEffectSpec& DamageSpec, AActor* TargetAvatar);

	/** 대상이 받는 피해 배율. 표식이면 1보다 크다. */
	static float GetDamageTakenMultiplier(const UAbilitySystemComponent* TargetASC);

	/** 공격자가 주는 피해 배율. 약화면 1보다 작다. */
	static float GetDamageDealtMultiplier(const UAbilitySystemComponent* SourceASC);
	
	// ---------- Mass 몬스터 ----------

	/** Mass 몬스터가 피해를 받은 뒤 속성 상태이상을 건다. 빙결은 기존 경직 시간(HitReaction)을 늘려 멈춘다. */
	static void ApplyElementStatusToMass(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
		EASElement Element, EASStaggerResistance Resistance, double CurrentTimeSeconds);
	static void ApplyHitStatusToMass(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
		const FASCombatImpactContext& Impact, EASStaggerResistance Resistance, double CurrentTimeSeconds);

	/** Mass 몬스터가 받는 피해 배율. 표식이면 1보다 크다. */
	static float GetMassDamageTakenMultiplier(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
		double CurrentTimeSeconds);

	/** Mass 몬스터가 주는 피해 배율. 약화면 1보다 작다. 공격 Processor 안에서 호출한다. */
	static float GetMassDamageDealtMultiplier(const FMassExecutionContext& Context, const FMassEntityHandle& Entity,
		double CurrentTimeSeconds);

private:
	static void ApplyElementStatusToActorInternal(AActor* Target, AActor* Instigator, EASElement Element,
		bool bFromMassMonster);
};
