#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "ASElementStatusEffects.generated.h"

/** 속성 상태이상 GE 공통 부모. 지속 시간은 적용할 때 Spec에서 정한다 (ASElementStatusLibrary). */
UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASElementStatusEffectBase : public UGameplayEffect
{
	GENERATED_BODY()

public:
	UASElementStatusEffectBase();

protected:
	/** 대상에게 붙일 상태 태그와 GameplayCue 태그를 등록한다. */
	void SetupStatus(const FGameplayTag& StatusTag, const FGameplayTag& CueTag);
};

/** 화상: 1초마다 Data.Damage(SetByCaller, 음수)만큼 체력을 깎는다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementBurnEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASElementBurnEffect();
};

/** 빙결: 상태 태그만 붙인다. 정지는 태그를 보고 캐릭터·컨트롤러가 처리한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementFrozenEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASElementFrozenEffect();
};

/** 표식: 받는 피해 증가. 배율은 HealthAttributeSet에서 태그를 보고 곱한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementMarkedEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASElementMarkedEffect();
};

/** 약화: 주는 피해 감소. 배율은 HealthAttributeSet에서 공격자 태그를 보고 곱한다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementWeakenedEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASElementWeakenedEffect();
};

/** 빙결 재적용 대기. 태그만 붙인다. */
UCLASS()
class APOCALYPSESURVIVAL_API UASElementFreezeCooldownEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASElementFreezeCooldownEffect();
};

/** Temporary multiplicative movement penalty from a cryogenic round. */
UCLASS()
class APOCALYPSESURVIVAL_API UASAmmoSlowEffect : public UASElementStatusEffectBase
{
	GENERATED_BODY()

public:
	UASAmmoSlowEffect();
};
