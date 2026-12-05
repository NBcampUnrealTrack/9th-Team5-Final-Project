#pragma once

#include "CoreMinimal.h"
#include "MassEntityTraitBase.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterDeathExplosionFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterFlankTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveSupportTypes.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "ASMassMonsterTrait.generated.h"

class UASMonsterDefinition;
class UASMonsterPatternSet;
class UASMonsterStatDefinition;

/**
 * 일반 몬스터 Entity의 프로젝트 전용 데이터 구성을 추가한다.
 * 이동, NavMesh, 회피, 표현, LOD Trait는 Entity Config에서 별도로 조합한다.
 */
UCLASS(meta = (DisplayName = "AS Mass Monster"))
class APOCALYPSESURVIVAL_API UASMassMonsterTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	/** 설정하면 기존 Actor 몬스터와 공유하는 능력치를 Parameters에 덮어쓴다. */
	UPROPERTY(EditAnywhere, Category = "Monster")
	TObjectPtr<UASMonsterDefinition> MonsterDefinition;

	/** MonsterDefinition이 없는 Mass 전용 몬스터도 사용할 공통 스탯 원본이다. */
	UPROPERTY(EditAnywhere, Category = "Monster|Stats")
	TObjectPtr<UASMonsterStatDefinition> StatDefinition;

	/** Mass 전용 공격 패턴·쿨다운·갱신 주기와 Definition이 없을 때 사용할 기본값. */
	UPROPERTY(EditAnywhere, Category = "Monster")
	FASMassMonsterConfigFragment Parameters;

	/** Adds the authoritative timeline for an opt-in presentation state. */
	UPROPERTY(EditAnywhere, Category = "Monster|Presentation")
	bool bUseVisualState = false;

	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Revive")
	FASMassMonsterReviveConfigFragment ReviveParameters;

	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Revive Support")
	FASMassMonsterReviveSupportConfigFragment ReviveSupportParameters;

	UPROPERTY(EditAnywhere, Category = "Monster|Movement|Flank")
	FASMassMonsterFlankConfigFragment FlankParameters;

	/** Melee 종류와 Summon의 fallback 근접 공격에만 Archetype Fragment로 추가한다. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Melee")
	FASMassMonsterMeleeConfigFragment MeleeParameters;

	/** Extra damage and presentation used after a Suicide entity dies. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Death Explosion")
	FASMassMonsterDeathExplosionConfigFragment DeathExplosionParameters;

	/** Optional single-projectile pattern source for RangedProjectile entities. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Ranged")
	TObjectPtr<UASMonsterPatternSet> RangedProjectilePatternSet;

	/** Muzzle position relative to the ground-based Mass transform, in centimeters. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Ranged")
	FVector RangedPatternMuzzleOffset = FVector(19.0, 0.0, 35.0);

	/** Scales both the pattern's Niagara effect and its projectile hit sphere. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Ranged", meta = (ClampMin = "0.05"))
	float RangedPatternProjectileScale = 0.45f;

	/** Maximum horizontal turn speed while aiming before starting a ranged attack. */
	UPROPERTY(EditAnywhere, Category = "Monster|Combat|Ranged", meta = (ClampMin = "1.0", Units = "deg/s"))
	float RangedAimRotationRateDegrees = 360.0f;

	/** 낮 스폰 Entity의 기본 귀환 반경. 실제 스폰 지점 설정으로 덮어쓸 수 있다. */
	UPROPERTY(EditAnywhere, Category = "Monster|Home", meta = (ClampMin = "0.0", Units = "cm"))
	float DefaultLeashRadius = 2000.0f;

	UPROPERTY(EditAnywhere, Category = "Monster|Home", meta = (ClampMin = "1.0", Units = "cm"))
	float DefaultReturnAcceptanceRadius = 100.0f;

};

