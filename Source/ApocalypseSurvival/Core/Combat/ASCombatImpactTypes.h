#pragma once

#include "CoreMinimal.h"
#include "ASCombatImpactTypes.generated.h"

/**
 * 공격이 전달하는 제어력 프리셋이다.
 * 피해량과 독립적으로 선택하며, 개별 공격에 경직 시간이나 강인도 수치를 추가하지 않는다.
 */
UENUM(BlueprintType)
enum class EASImpactPreset : uint8
{
	None UMETA(DisplayName = "None"),
	Standard UMETA(DisplayName = "Standard"),
	Rapid UMETA(DisplayName = "Rapid"),
	Heavy UMETA(DisplayName = "Heavy"),
	Knockdown UMETA(DisplayName = "Knockdown")
};

/** 몬스터 원형이 가지는 경직 저항 등급이다. 플레이어는 별도 규칙을 사용한다. */
UENUM(BlueprintType)
enum class EASStaggerResistance : uint8
{
	Normal UMETA(DisplayName = "Normal"),
	Elite UMETA(DisplayName = "Elite"),
	Boss UMETA(DisplayName = "Boss")
};

/** 프리셋과 저항 등급을 조합해 결정되는 최종 피격 결과다. */
UENUM(BlueprintType)
enum class EASResolvedHitReaction : uint8
{
	None UMETA(DisplayName = "None"),
	VisualOnly UMETA(DisplayName = "Visual Only"),
	WeakStagger UMETA(DisplayName = "Weak Stagger"),
	StrongStagger UMETA(DisplayName = "Strong Stagger"),
	Knockdown UMETA(DisplayName = "Knockdown")
};

UENUM(BlueprintType)
enum class EASKnockdownPhase : uint8
{
	None,
	Falling,
	Lying,
	GettingUp,
	Groggy
};

/**
 * 공격과 몬스터의 속성. 상성: 불 > 얼음 > 대지 > 불, 빛 <-> 어둠.
 * 몬스터는 자기 속성을 가지고, 그 속성을 이기는 속성으로 맞으면 약점 피해를 받는다.
 */
UENUM(BlueprintType)
enum class EASElement : uint8
{
	None UMETA(DisplayName = "None"),
	Fire UMETA(DisplayName = "Fire"),
	Ice UMETA(DisplayName = "Ice"),
	Earth UMETA(DisplayName = "Earth"),
	Light UMETA(DisplayName = "Light"),
	Dark UMETA(DisplayName = "Dark")
};

UENUM(BlueprintType)
enum class EASAmmoControlKind : uint8
{
	None,
	Slow,
	Stun
};

/** Control applied to normal monsters by an ammunition hit. */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASAmmoMonsterControl
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo")
	EASAmmoControlKind Kind = EASAmmoControlKind::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo",
		meta = (ClampMin = "0.0", Units = "s", EditCondition = "Kind != EASAmmoControlKind::None", EditConditionHides))
	float Duration = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo",
		meta = (ClampMin = "0.01", ClampMax = "1.0", EditCondition = "Kind == EASAmmoControlKind::Slow", EditConditionHides))
	float MoveSpeedMultiplier = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo",
		meta = (ClampMin = "0.0", ClampMax = "1.0", EditCondition = "Kind == EASAmmoControlKind::Stun", EditConditionHides))
	float StunChance = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ammo",
		meta = (ClampMin = "0.0", Units = "s", EditCondition = "Kind == EASAmmoControlKind::Stun", EditConditionHides))
	float StunReapplyCooldown = 0.0f;

	bool AppliesSlow() const { return Kind == EASAmmoControlKind::Slow && Duration > 0.0f; }
	bool RollStun(double CurrentTime, double NextStunTime) const
	{
		return Kind == EASAmmoControlKind::Stun && Duration > 0.0f && CurrentTime >= NextStunTime
			&& (StunChance >= 1.0f || (StunChance > 0.0f && FMath::FRand() < StunChance));
	}
};

/**
 * 피해 Effect와 별개로 한 공격의 경직 의도를 전달하는 런타임 정보다.
 * Actor와 Mass 대상이 동일한 프리셋으로 판정하도록 CombatTargetSubsystem 경로에서 사용한다.
 */
USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASCombatImpactContext
{
	GENERATED_BODY()

	/** None이면 피해와 피격 표현만 적용하고 실제 경직은 요청하지 않는다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact")
	EASImpactPreset Preset = EASImpactPreset::None;

	/** 0이면 플레이어 설정값을 쓰고, 양수면 플레이어 넉다운 시간을 초 단위로 덮어쓴다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0.0", Units = "s"))
	float PlayerReactionDurationOverride = 0.0f;

	/** Ability 활성화 또는 투사체 한 발에 부여하는 0 이상의 식별자. 적중 중복 방지와 디버깅에 사용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0", UIMin = "0"))
	int32 AttackInstanceId = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact")
	FVector_NetQuantize HitLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact")
	FVector_NetQuantizeNormal HitDirection = FVector::ForwardVector;

	/** 0보다 크면 넉다운 프리셋이 쓰러짐 대신 이 시간(초) 동안의 그로기(행동불가)로 적용된다. 이후 넉다운 공격이 들어오면 그로기를 끊고 쓰러진다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0.0", Units = "s"))
	float PlayerGroggyDuration = 0.0f;

	/** 0보다 크면 플레이어 넉다운 쓰러짐 애니메이션을 이 시간(초) 동안 공중에서 반쯤 누운 자세로 멈췄다가, 시간이 지나면 이어서 재생한다. 공중에 띄우는 공격용. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0.0", Units = "s"))
	float PlayerAirHangTime = 0.0f;

	/** PlayerAirHangTime과 함께 쓴다. 착지한 뒤 누운 채로 있다가 일어나기 시작하기까지의 시간(초). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0.0", Units = "s"))
	float PlayerLandingLieDuration = 0.0f;

	/** true면 이미 넉다운 보호(State.StaggerProtected) 중인 플레이어에게도 넉다운을 다시 적용한다. 돌진 접촉 직후의 어퍼컷처럼 이어지는 연계기용. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact")
	bool bIgnorePlayerStaggerProtection = false;

	/** true면 플레이어 넉다운 시 공격자를 향해 돌려 세운 뒤 쓰러짐 애니메이션을 재생한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact")
	bool bAlignPlayerFallToHitDirection = false;

	/** Normal 저항 몬스터에만 적용하는 서버 권한 위치 이동 거리. 0이면 물리 넉백 없음. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Impact", meta = (ClampMin = "0.0", Units = "cm"))
	float KnockbackDistance = 0.0f;

	/** 공격 속성. 대상 몬스터의 약점이면 추가 피해, 상태이상의 종류도 이 값으로 정한다. None이면 무속성. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Combat|Element")
	EASElement Element = EASElement::None;

	/** Additional damage around a confirmed ammunition hit, excluding the direct target. */
	UPROPERTY(BlueprintReadOnly, Category = "Combat|Ammo")
	float AmmoSplashRadius = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Combat|Ammo")
	float AmmoSplashDamageMultiplier = 0.0f;

	bool bApplyElementStatus = true;
	FASAmmoMonsterControl AmmoControl;

	/** Confirmed hits from this attack can play the selected ammunition's cosmetic. */
	bool bElementalAmmo = false;

	/** Mass 피해 판정으로 전달하는 환경 피해 숫자 표시 요청이다. */
	bool bEnvironmentalDamageNumber = false;

	/** Projectile approach and per-shot variation used only for the impact visual. */
	TOptional<FVector> AmmoTraceOrigin;
	FVector AmmoTraceDirection = FVector::ZeroVector;
	FVector2D AmmoVisualOffset = FVector2D::ZeroVector;

	bool RequestsControlReaction() const { return Preset != EASImpactPreset::None; }
	bool HasAmmoSplash() const { return AmmoSplashRadius > 0.0f && AmmoSplashDamageMultiplier > 0.0f; }
	EASElement GetStatusElement() const { return bApplyElementStatus ? Element : EASElement::None; }
	bool RequestsAmmoVisual() const
	{
		return bElementalAmmo && Element != EASElement::None && (Element != EASElement::Fire || HasAmmoSplash());
	}

	void SetAmmoVisualTrace(const FVector& Start, const FVector& End)
	{
		if (RequestsAmmoVisual())
		{
			AmmoTraceOrigin = Start;
			AmmoTraceDirection = (End - Start).GetSafeNormal2D();
		}
	}
};
