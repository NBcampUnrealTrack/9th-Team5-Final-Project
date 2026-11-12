#pragma once

#include "CoreMinimal.h"
#include "GAS/Characters/Enemies/Abilities/ASMonsterPatternAbility.h"
#include "ASMonsterComboAbility.generated.h"

class UAbilityTask_WaitGameplayEvent;

/** Legacy sequential combo entry. Kept so existing combo assets remain valid. */
USTRUCT(BlueprintType)
struct FASMonsterComboStep
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag AbilityTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (Categories = "Event"))
	FGameplayTag CompletionEventTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.0", Units = "s"))
	float TransitionDelay = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.01", Units = "s"))
	float Timeout = 3.0f;
};

/** Selects a single fixed step or one weighted variant for a combo stage. */
UENUM(BlueprintType)
enum class EASMonsterComboStageSelectionMode : uint8
{
	Single,
	WeightedRandom
};

/** A candidate ability for a combo stage. */
USTRUCT(BlueprintType)
struct FASMonsterComboVariant
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (Categories = "Ability.Monster.Attack"))
	FGameplayTag AbilityTag;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (Categories = "Event"))
	FGameplayTag CompletionEventTag;

	/** Used only by WeightedRandom. A value of zero excludes this candidate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.0"))
	float Weight = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.01", Units = "s"))
	float Timeout = 3.0f;
};

/** One logical combo stage. A stage resolves to exactly one ability on the server. */
USTRUCT(BlueprintType)
struct FASMonsterComboStage
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo")
	EASMonsterComboStageSelectionMode SelectionMode = EASMonsterComboStageSelectionMode::Single;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (TitleProperty = "AbilityTag"))
	TArray<FASMonsterComboVariant> Variants;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combo", meta = (ClampMin = "0.0", Units = "s"))
	float TransitionDelay = 0.0f;
};

/**
 * A server-authoritative composite monster ability.
 * ComboStages is the current data model. ComboSteps is a legacy fallback for existing assets.
 */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASMonsterComboAbility : public UASMonsterPatternAbility
{
	GENERATED_BODY()

public:
	UASMonsterComboAbility();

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
	/** Preferred Stage-based data. When empty, ComboSteps is used for backwards compatibility. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Combo", meta = (TitleProperty = "SelectionMode"))
	TArray<FASMonsterComboStage> ComboStages;

	/** Existing linear combo data. Do not remove until existing assets are migrated. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AS|Monster|Combo", meta = (TitleProperty = "AbilityTag"))
	TArray<FASMonsterComboStep> ComboSteps;

private:
	void StartNextStep();
	bool ResolveStepForIndex(int32 StepIndex, FASMonsterComboStep& OutStep);
	bool ActivateStepWithPayload(const FASMonsterComboStep& Step);
	void BeginWaitingForStep(const FASMonsterComboStep& Step);
	void StopWaitingForStep();
	void CancelActiveStep();
	void FinishCombo(bool bWasCancelled);

	UFUNCTION()
	void OnStepCompleted(FGameplayEventData EventData);

	void OnStepTimedOut();

	int32 ActiveStepIndex = INDEX_NONE;
	FGameplayTag ActiveStepAbilityTag;
	FASMonsterComboStep ActiveStep;
	FGameplayEventData PendingStepPayload;
	bool bHasPendingStepPayload = false;
	FTimerHandle StepTimeoutTimerHandle;
	FTimerHandle TransitionTimerHandle;

	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_WaitGameplayEvent> CompletionEventTask;
};
