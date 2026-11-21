#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "ASRelicEffects.generated.h"

/**
 * 유물 GA 가 적용하는 GameplayEffect. GE 에셋 없이 C++ 클래스로 정의한다(UASModuleStatEffect 와 같은 방식).
 * 수치는 SetByCaller(Data.Relic.Magnitude / Data.Relic.Range)로, 지속시간은 Spec.SetDuration 으로 GA 가 넣는다.
 * BP 에서 GE 를 따로 만들고 싶으면 이 클래스를 부모로 BP GE 를 만들어 GA 의 Effect 프로퍼티에 넣으면 된다.
 */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASRelicEffectBase : public UGameplayEffect
{
	GENERATED_BODY()

protected:
	void AddSetByCallerModifier(const FGameplayAttribute& Attribute, const FGameplayTag& DataTag);
	void MakeInfinite();
	/** 실제 지속시간은 GA 가 Spec.SetDuration 으로 덮어쓴다. */
	void MakeTimed();
};

/** 모든 피해 증가 (무한) - 4번 이동 스택, 6번 미처치 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_DamageBonus : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_DamageBonus();
};

/** 모든 피해 증가 (지속시간) - 5번 멀티킬, 10번 랜덤(피해) */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_DamageBonusTimed : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_DamageBonusTimed();
};

/** 스킬 피해 증가 (무한) - 1번 저마나 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_SkillDamageBonus : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_SkillDamageBonus();
};

/** 평타 강화타 피해 증가 (무한) - 2번 3타 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_FinisherDamageBonus : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_FinisherDamageBonus();
};

/** 마나 회복 (즉발) - 3번 회피 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_RestoreMana : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_RestoreMana();
};

/** 원거리 피해 증가 + 기준 거리 (무한) - 8번 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_FarDamage : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_FarDamage();
};

/** 근거리 피해 증가 + 기준 거리 (무한) - 9번 */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_CloseDamage : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_CloseDamage();
};

/** 이동 속도 증가 (지속시간) - 10번 랜덤(이속) */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_MoveSpeedTimed : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_MoveSpeedTimed();
};

/** 받는 피해 감소 증가 (지속시간) - 10번 랜덤(피해감소) */
UCLASS()
class APOCALYPSESURVIVAL_API UASRelicEffect_DamageReductionTimed : public UASRelicEffectBase
{
	GENERATED_BODY()

public:
	UASRelicEffect_DamageReductionTimed();
};
