#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "ASBossSpiderMeleeImpactGameplayCue.generated.h"

class UNiagaraSystem;

/** 실제 근접공격 적중 위치에서만 실행되는 일회성 Impact Cue다. */
UCLASS(Abstract, Blueprintable)
class APOCALYPSESURVIVAL_API UASBossSpiderMeleeImpactGameplayCue : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual bool OnExecute_Implementation(AActor* MyTarget,
		const FGameplayCueParameters& Parameters) const override;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact")
	TObjectPtr<UNiagaraSystem> ImpactSystem;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning")
	FVector ImpactColor = FVector(3.8f, 0.7f, 0.45f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.0"))
	float Brightness = 1800.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.0"))
	float FlareAlpha = 3.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.01", Units = "s"))
	float SparkLifetime = 0.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.01", Units = "s"))
	float FlareLifetime = 0.10f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.01", Units = "s"))
	float RefractionLifetime = 0.20f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning")
	FVector2D FlareSize = FVector2D(3.0f, 120.0f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.0"))
	float RefractionSize = 24.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.0"))
	float SparkSize = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0"))
	int32 SparkCount = 14;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning",
		meta = (ClampMin = "0.0", Units = "cm/s"))
	float SparkVelocity = 380.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boss Spider|Melee Impact|Tuning")
	FVector EffectScale = FVector(0.65f);
};
