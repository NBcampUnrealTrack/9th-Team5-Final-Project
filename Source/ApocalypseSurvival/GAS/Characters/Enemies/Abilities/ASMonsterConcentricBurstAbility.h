#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "ASMonsterConcentricBurstAbility.generated.h"

class AASMonsterAttackIndicatorActor;
class AASBossSpiderStoneRupture;

/** Reusable outward-moving annulus burst. The origin may be supplied by a Combo completion payload. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterConcentricBurstAbility : public UASMonsterComboStepAbility
{
	GENERATED_BODY()

public:
	UASMonsterConcentricBurstAbility();

	virtual void ActivateAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(
		const FGameplayAbilitySpecHandle Handle,
		const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo,
		bool bReplicatedEndAbility,
		bool bWasCancelled) override;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "1"))
	int32 RingCount = 3;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "0.0", Units = "cm"))
	float FirstRingRadius = 650.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "0.0", Units = "cm"))
	float RingRadiusStep = 250.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "1.0", Units = "cm"))
	float RingWidth = 220.0f;

	/** Spacing between cosmetic ground eruptions placed around an exploding ring. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "50.0", Units = "cm"))
	float GroundBurstSpacing = 180.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "0.05", Units = "s"))
	float TelegraphDuration = 0.22f;

	/** Time between the start of neighboring ring telegraphs. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "0.05", Units = "s"))
	float RingStartInterval = 0.30f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (ClampMin = "0.0"))
	float DamageScale = 0.45f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst", meta = (Categories = "GameplayCue"))
	FGameplayTag BurstCueTag;

	/** Optional replicated eruption actor. When empty, the ability uses the configured burst cue. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Concentric Burst")
	TSubclassOf<AASBossSpiderStoneRupture> StoneRuptureClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Telegraph")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

private:
	void BeginCurrentRing();
	void ExplodeCurrentRing();
	void SpawnCurrentRingIndicator();
	void DestroyCurrentRingIndicator();
	void ApplyCurrentRingDamage();
	void PlayCurrentRingPresentation(ACharacter& Character, float RingRadius);
	FGameplayEffectSpecHandle MakeScaledDamageSpec() const;
	float GetCurrentRingRadius() const;

	int32 CurrentRingIndex = 0;
	FVector BurstOrigin = FVector::ZeroVector;
	TWeakObjectPtr<AASMonsterAttackIndicatorActor> ActiveIndicator;
	FTimerHandle TelegraphTimerHandle;
	FTimerHandle NextRingTimerHandle;
};
