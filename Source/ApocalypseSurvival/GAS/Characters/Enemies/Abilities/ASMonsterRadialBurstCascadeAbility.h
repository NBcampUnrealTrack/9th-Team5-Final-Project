#pragma once

#include "CoreMinimal.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterComboStepAbility.h"
#include "ASMonsterRadialBurstCascadeAbility.generated.h"

class AASMonsterAttackIndicatorActor;

/**
 * 보스를 중심으로 여러 개의 연속된 부채꼴 공격이 바깥쪽으로 밀려 나가는 패턴.
 * 인접한 부채꼴을 두 그룹으로 나눠 순차 실행하므로 첫 확산 사이가 다음 확산의 회피 공간이 된다.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterRadialBurstCascadeAbility : public UASMonsterComboStepAbility
{
	GENERATED_BODY()

public:
	UASMonsterRadialBurstCascadeAbility();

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
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "2"))
	int32 DirectionCount = 8;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "1"))
	int32 BurstStageCount = 8;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.0", Units = "cm"))
	float InitialBurstRadius = 250.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "1.0", Units = "cm"))
	float BurstStepDistance = 190.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "1.0", ClampMax = "179.0", Units = "deg"))
	float SectorAngleDegrees = 70.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "1"))
	int32 SweepGroupCount = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.05", Units = "s"))
	float TelegraphDuration = 0.8f;

	/** Follow-up X sweep warning duration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.05", Units = "s"))
	float FollowupTelegraphDuration = 0.8f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.0", Units = "s"))
	float StageDelay = 0.09f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.0", Units = "s"))
	float GroupDelay = 0.35f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan")
	bool bRandomStartAngle = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (ClampMin = "0.0"))
	float DamageScale = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Radial Fan", meta = (Categories = "GameplayCue"))
	FGameplayTag BurstCueTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Telegraph")
	TSubclassOf<AASMonsterAttackIndicatorActor> IndicatorClass;

private:
	void BeginCurrentGroup();
	void BeginCurrentStage();
	void SpawnCurrentGroupIndicators();
	void DestroyCurrentGroupIndicators();
	void ApplyCurrentStageDamage();
	FGameplayEffectSpecHandle MakeScaledDamageSpec() const;
	bool IsDirectionActiveForCurrentGroup(int32 DirectionIndex) const;
	float GetStageOuterDistance() const;
	FVector GetStageDirection(int32 DirectionIndex) const;

	int32 CurrentGroupIndex = 0;
	int32 CurrentStageIndex = 0;
	float StartAngleDegrees = 0.0f;
	FVector CascadeOrigin = FVector::ZeroVector;
	FASCombatTargetHitSet HitTargetsThisGroup;
	TArray<TWeakObjectPtr<AASMonsterAttackIndicatorActor>> ActiveIndicators;
	FTimerHandle TelegraphTimerHandle;
	FTimerHandle NextStageTimerHandle;
};
