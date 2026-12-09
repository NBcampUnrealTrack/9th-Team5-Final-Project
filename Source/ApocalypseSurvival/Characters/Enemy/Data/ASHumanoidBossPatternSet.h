#pragma once

#include "CoreMinimal.h"
#include "Characters/Enemy/Data/ASMonsterPatternSet.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "ASHumanoidBossPatternSet.generated.h"

class UGameplayEffect;

USTRUCT(BlueprintType)
struct APOCALYPSESURVIVAL_API FASHumanoidBossMeleeConfig : public FASMonsterPatternRuntimeConfig
{
	GENERATED_BODY()

	/** 0 is phase-independent; 1 and 2 select the matching grip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Phase", meta = (ClampMin = "0", ClampMax = "2"))
	uint8 RequiredPhase = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float WindupTime = 0.65f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.0"))
	float RecoveryTime = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta = (ClampMin = "0.01"))
	float MontagePlayRate = 1.0f;
	/** Zero keeps the phase modifier; positive values specify the final windup time multiplier. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing", meta=(ClampMin="0"))
	float WindupTimeScaleOverride = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing")
	bool bFitRecoveryMontageToTime = false;
	/** Use the first Event.Skill.Hit notify as the server hit time; no damage if it is missing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing")
	bool bUseMontageHitTiming = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "1.0", Units = "cm"))
	float HitRadius = 250.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "1.0", ClampMax = "360.0"))
	float HitAngleDegrees = 100.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage")
	TSubclassOf<UGameplayEffect> DamageEffectClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float BaseDamage = 20.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage", meta = (ClampMin = "0.0"))
	float AttackPowerScale = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit")
	EASImpactPreset ImpactPreset = EASImpactPreset::Standard;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0"))
	float PlayerKnockbackSpeed = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit", meta = (ClampMin = "0.0", Units = "s"))
	float PlayerReactionDuration = 0.0f;

	bool IsValid() const;
};

UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASHumanoidBossPatternSet : public UASMonsterPatternSet
{
	GENERATED_BODY()

public:
	UASHumanoidBossPatternSet();
	/** 에디터 스크립팅용: 이름으로 찾은 패턴의 쿨타임(초)을 바꾼다. Python은 EditDefaultsOnly 구조체 멤버를 직접 못 바꾼다. 패턴이 없으면 false. */
	UFUNCTION(BlueprintCallable, Category = "Pattern Set|Editor")
	static bool SetPatternCooldown(UASHumanoidBossPatternSet* PatternSet, FName PatternIdName, float CooldownSeconds);
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};
