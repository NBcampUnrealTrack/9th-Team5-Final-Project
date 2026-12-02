#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "Modules/Data/ASModuleReaction.h"
#include "ASModuleReactionRuntime.generated.h"

class UAbilitySystemComponent;
class UGameplayAbility;
struct FOnAttributeChangeData;
struct FAbilityEndedData;
struct FASModuleBalanceRow;
struct FGameplayEventData;

UCLASS()
class APOCALYPSESURVIVAL_API UASModuleResourceEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UASModuleResourceEffect();
	static void Restore(UAbilitySystemComponent* ASC, UObject* Source, EASModuleAction Action, float Amount);
};

/** One runtime per equipped loadout, with at most one timer for all reactions.
 * All definitions are copied at run start; table edits cannot mutate a running buff.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleReactionRuntime : public UObject
{
	GENERATED_BODY()
public:
	void AddDefinition(const FASModuleBalanceRow& Row);
	void Start(UAbilitySystemComponent* InASC);
	void Stop();
	virtual UWorld* GetWorld() const override;
	float AbsorbDamage(float Damage, const FGameplayEffectSpec& Spec);
	float ConsumeBasicAttackDamageBonus();

private:
	struct FReactionState
	{
		FASModuleReaction Rule;
		float Value = 0.0f;
		EASModuleValueMode ValueMode = EASModuleValueMode::Flat;
		double ReadyAt = 0.0;
		double ExpiresAt = 0.0;
		double StartedAt = 0.0;
		FActiveGameplayEffectHandle Buff;
		int32 Stacks = 0;
		int32 ArmedHitSerial = 0;
		int32 RefundedManaSerial = 0;
		int32 RefundedStaminaSerial = 0;
		int32 AllyScale = 1;
		float BarrierRemaining = 0.0f;
		double ConditionSince = -1.0;
	};
	bool CanReact() const;
	bool Matches(EASModuleCondition Condition) const;
	bool MatchesRule(FReactionState& State);
	int32 CountNearbyAllies() const;
	void Dispatch(EASModuleTrigger Trigger);
	void Tick();
	void RefreshContinuous();
	void ApplyBuff(FReactionState& State);
	void RemoveBuff(FReactionState& State);
	void ClampResources();
	void OnKill(const FGameplayEventData* Payload);
	void OnHit(const FGameplayEventData* Payload);
	void OnAttributeChanged(const FOnAttributeChangeData& Data);
	void OnAbilityCommitted(UGameplayAbility* Ability);
	void OnAbilityEnded(const FAbilityEndedData& Data);
	void OnStatusTagChanged(FGameplayTag Tag, int32 Count);
	bool HasInput(const UGameplayAbility* Ability, const FGameplayTag& Input) const;
	void RestoreAllies(const FReactionState& State, float Scale);
	float RecoveryAmount(const FReactionState& State, const UAbilitySystemComponent* Target) const;
	void TouchCombat();

	TWeakObjectPtr<UAbilitySystemComponent> ASC;
	TWeakObjectPtr<UWorld> RuntimeWorld;
	TArray<FReactionState> States;
	FTimerHandle Timer;
	FDelegateHandle KillDelegate, HitDelegate, CommitDelegate, EndDelegate;
	TArray<TPair<FGameplayAttribute, FDelegateHandle>> AttributeDelegates;
	TArray<TPair<FGameplayTag, FDelegateHandle>> TagDelegates;
	TSet<FGameplayAbilitySpecHandle> CommittedAbilities;
	double LastTick = 0.0, LastHit = -100.0, LastHurt = -100.0, LastDodge = -100.0, LastKill = -100.0;
	double LastEnemyCombat = -100.0;
	int32 ComboHits = 0, StreakKills = 0;
	int32 HitSerial = 0, ManaSerial = 0, StaminaSerial = 0;
	float RecentDamage = 0.0f, RecentManaSpent = 0.0f, RecentStaminaSpent = 0.0f;
	double LastManaSpentAt = -100.0, LastStaminaSpentAt = -100.0;
	bool bInCombat = false, bMoving = false, bDispatching = false;
};
