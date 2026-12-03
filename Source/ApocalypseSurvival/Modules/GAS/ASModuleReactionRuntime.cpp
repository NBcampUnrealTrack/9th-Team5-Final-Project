#include "Modules/GAS/ASModuleReactionRuntime.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Framework/ASPlayerState.h"
#include "Core/Input/ASInputTags.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameplayEffectExtension.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Modules/Data/ASModuleBalanceRows.h"
#include "Modules/GAS/ASModuleStatEffect.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageEffect.h"
#include "Mass/Monster/Combat/ASMonsterDamageable.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

namespace
{
UE_DEFINE_GAMEPLAY_TAG_STATIC(HealthTag, "Data.Module.Reaction.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(ManaTag, "Data.Module.Reaction.Mana");
UE_DEFINE_GAMEPLAY_TAG_STATIC(StaminaTag, "Data.Module.Reaction.Stamina");
UE_DEFINE_GAMEPLAY_TAG_STATIC(ZoneEffectTag, "Effect.Zone");

bool IsEnemyDamage(const FGameplayEffectSpec& Spec)
{
	return !Spec.GetDynamicAssetTags().HasTag(ZoneEffectTag)
		&& ((Spec.Def && Spec.Def->IsA<UASMassMonsterDamageEffect>())
			|| Cast<AASMonsterCharacter>(Spec.GetContext().GetOriginalInstigator()));
}

float Ratio(const UAbilitySystemComponent* ASC, FGameplayAttribute Current, FGameplayAttribute Maximum)
{
	const float Max = ASC->GetNumericAttribute(Maximum);
	return Max > 0.0f ? ASC->GetNumericAttribute(Current) / Max : 0.0f;
}
bool IsRegeneration(EASModuleAction Action)
{
	return (Action >= EASModuleAction::RegenerateHealth && Action <= EASModuleAction::RegenerateStamina)
		|| (Action >= EASModuleAction::RegenerateAllyHealth && Action <= EASModuleAction::RegenerateAllyStamina);
}
bool IsAllyRecovery(EASModuleAction Action)
{
	return (Action >= EASModuleAction::RestoreAllyHealth && Action <= EASModuleAction::RestoreAllyStamina)
		|| (Action >= EASModuleAction::RegenerateAllyHealth && Action <= EASModuleAction::RegenerateAllyStamina);
}
}

UASModuleResourceEffect::UASModuleResourceEffect()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	const auto Add = [this](FGameplayAttribute Attribute, FGameplayTag Tag)
	{
		FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		FSetByCallerFloat Caller;
		Caller.DataTag = Tag;
		Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Caller);
	};
	Add(UASHealthAttributeSet::GetHealthAttribute(), HealthTag);
	Add(UASPlayerAttributeSet::GetManaAttribute(), ManaTag);
	Add(UASPlayerAttributeSet::GetStaminaAttribute(), StaminaTag);
}

void UASModuleResourceEffect::Restore(UAbilitySystemComponent* ASC, UObject* Source, EASModuleAction Action, float Amount)
{
	if (!ASC || !ASC->IsOwnerActorAuthoritative() || !FMath::IsFinite(Amount) || Amount <= 0.0f) return;
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(Source);
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(StaticClass(), 1.0f, Context);
	if (!Spec.IsValid()) return;
	Spec.Data->SetSetByCallerMagnitude(HealthTag, Action == EASModuleAction::RestoreHealth || Action == EASModuleAction::RegenerateHealth ? Amount : 0.0f);
	Spec.Data->SetSetByCallerMagnitude(ManaTag, Action == EASModuleAction::RestoreMana || Action == EASModuleAction::RegenerateMana ? Amount : 0.0f);
	Spec.Data->SetSetByCallerMagnitude(StaminaTag, Action == EASModuleAction::RestoreStamina || Action == EASModuleAction::RegenerateStamina ? Amount : 0.0f);
	ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
}

UWorld* UASModuleReactionRuntime::GetWorld() const { return RuntimeWorld.Get(); }

void UASModuleReactionRuntime::AddDefinition(const FASModuleBalanceRow& Row)
{
	if (!Row.Reaction.IsEnabled()) return;
	FReactionState& State = States.AddDefaulted_GetRef();
	State.Rule = Row.Reaction;
	State.Value = Row.CoreValue;
	State.ValueMode = Row.ValueMode;
}

void UASModuleReactionRuntime::Start(UAbilitySystemComponent* InASC)
{
	if (!InASC || !InASC->IsOwnerActorAuthoritative() || States.IsEmpty()) return;
	Stop();
	ASC = InASC;
	RuntimeWorld = InASC->GetWorld();
	LastTick = GetWorld()->GetTimeSeconds();
	LastHit = LastHurt = LastDodge = LastKill = LastTick - 100.0;
	LastEnemyCombat = LastTick - 100.0;
	ComboHits = StreakKills = 0;
	HitSerial = ManaSerial = StaminaSerial = 0;
	RecentDamage = RecentManaSpent = RecentStaminaSpent = 0.0f;
	LastManaSpentAt = LastStaminaSpentAt = LastTick - 100.0;
	bInCombat = false;
	bMoving = InASC->GetAvatarActor() && InASC->GetAvatarActor()->GetVelocity().SizeSquared2D() > 100.0f;
	KillDelegate = InASC->GenericGameplayEventCallbacks.FindOrAdd(ASCombatEvents::EnemyKilled).AddUObject(this, &ThisClass::OnKill);
	HitDelegate = InASC->GenericGameplayEventCallbacks.FindOrAdd(ASCombatEvents::DamageDealt).AddUObject(this, &ThisClass::OnHit);
	CommitDelegate = InASC->AbilityCommittedCallbacks.AddUObject(this, &ThisClass::OnAbilityCommitted);
	EndDelegate = InASC->OnAbilityEnded.AddUObject(this, &ThisClass::OnAbilityEnded);
	for (FGameplayAttribute Attribute : {UASHealthAttributeSet::GetHealthAttribute(), UASPlayerAttributeSet::GetManaAttribute(), UASPlayerAttributeSet::GetStaminaAttribute()})
	{
		AttributeDelegates.Emplace(Attribute, InASC->GetGameplayAttributeValueChangeDelegate(Attribute).AddUObject(this, &ThisClass::OnAttributeChanged));
	}
	const FGameplayTag StatusTags[] = {ASGameplayTags::State_Casting, ASGameplayTags::State_Dodging, ASGameplayTags::State_Dead, ASGameplayTags::State_Downed};
	for (FGameplayTag Tag : StatusTags)
		TagDelegates.Emplace(Tag, InASC->RegisterGameplayTagEvent(Tag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ThisClass::OnStatusTagChanged));
	GetWorld()->GetTimerManager().SetTimer(Timer, this, &ThisClass::Tick, 0.2f, true);
	RefreshContinuous();
	Dispatch(EASModuleTrigger::AvatarReady);
}

void UASModuleReactionRuntime::Stop()
{
	TGuardValue<bool> Guard(bDispatching, true);
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(Timer);
	if (UAbilitySystemComponent* System = ASC.Get())
	{
		if (auto* Callback = System->GenericGameplayEventCallbacks.Find(ASCombatEvents::EnemyKilled)) Callback->Remove(KillDelegate);
		if (auto* Callback = System->GenericGameplayEventCallbacks.Find(ASCombatEvents::DamageDealt)) Callback->Remove(HitDelegate);
		System->AbilityCommittedCallbacks.Remove(CommitDelegate);
		System->OnAbilityEnded.Remove(EndDelegate);
		for (const auto& Pair : AttributeDelegates) System->GetGameplayAttributeValueChangeDelegate(Pair.Key).Remove(Pair.Value);
		AttributeDelegates.Reset();
		for (const auto& Pair : TagDelegates) System->RegisterGameplayTagEvent(Pair.Key, EGameplayTagEventType::NewOrRemoved).Remove(Pair.Value);
		TagDelegates.Reset();
		for (FReactionState& State : States)
		{
			RemoveBuff(State);
			State.ReadyAt = State.ExpiresAt = 0.0;
			State.Stacks = 0; State.BarrierRemaining = 0.0f; State.ConditionSince = -1.0;
			State.RefundedManaSerial = State.RefundedStaminaSerial = 0;
		}
	}
	ASC.Reset();
	RuntimeWorld.Reset();
	CommittedAbilities.Reset();
}

bool UASModuleReactionRuntime::CanReact() const
{
	const UAbilitySystemComponent* System = ASC.Get();
	if (!System || !System->IsOwnerActorAuthoritative() || !IsValid(System->GetAvatarActor())
		|| System->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| System->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
		|| System->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) <= 0.0f) return false;
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	return !GameState || !GameState->IsGameEnded();
}

bool UASModuleReactionRuntime::Matches(EASModuleCondition Condition) const
{
	if (!CanReact()) return false;
	const UAbilitySystemComponent* System = ASC.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	switch (Condition)
	{
	case EASModuleCondition::Always: return true;
	case EASModuleCondition::LowHealth:
	case EASModuleCondition::LowMana:
	case EASModuleCondition::LowStamina: return false;
	case EASModuleCondition::HighHealth: return Ratio(System, UASHealthAttributeSet::GetHealthAttribute(), UASHealthAttributeSet::GetMaxHealthAttribute()) >= 0.9f;
	case EASModuleCondition::HighMana: return Ratio(System, UASPlayerAttributeSet::GetManaAttribute(), UASPlayerAttributeSet::GetMaxManaAttribute()) >= 0.9f;
	case EASModuleCondition::HighStamina: return Ratio(System, UASPlayerAttributeSet::GetStaminaAttribute(), UASPlayerAttributeSet::GetMaxStaminaAttribute()) >= 0.9f;
	case EASModuleCondition::Moving: return System->GetAvatarActor()->GetVelocity().SizeSquared2D() > 100.0f;
	case EASModuleCondition::Stationary: return System->GetAvatarActor()->GetVelocity().SizeSquared2D() <= 100.0f;
	case EASModuleCondition::InCombat: return bInCombat;
	case EASModuleCondition::OutOfCombat: return !bInCombat;
	case EASModuleCondition::OutOfEnemyCombat: return Now - LastEnemyCombat >= 5.0;
	case EASModuleCondition::Casting: return System->HasMatchingGameplayTag(ASGameplayTags::State_Casting);
	case EASModuleCondition::Dodging: return System->HasMatchingGameplayTag(ASGameplayTags::State_Dodging);
	case EASModuleCondition::HurtRecently: return Now - LastHurt < 3.0;
	case EASModuleCondition::HitRecently: return Now - LastHit < 3.0;
	default: break;
	}
	bool bNearAlly = false, bNearDowned = false;
	if (const AGameStateBase* State = GetWorld()->GetGameState())
	{
		for (APlayerState* Player : State->PlayerArray)
		{
			const AASPlayerState* Ally = Cast<AASPlayerState>(Player);
			const UAbilitySystemComponent* AllyASC = Ally ? Ally->GetAbilitySystemComponent() : nullptr;
			const AActor* Avatar = AllyASC ? AllyASC->GetAvatarActor() : nullptr;
			if (!Avatar || AllyASC == System || AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
				|| FVector::DistSquared2D(Avatar->GetActorLocation(), System->GetAvatarActor()->GetActorLocation()) > FMath::Square(900.0f)) continue;
			bNearAlly = true;
			bNearDowned |= AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed);
		}
	}
	return Condition == EASModuleCondition::Alone ? !bNearAlly : Condition == EASModuleCondition::NearDownedAlly ? bNearDowned : bNearAlly;
}

void UASModuleReactionRuntime::ApplyBuff(FReactionState& State)
{
	if (State.Buff.IsValid() || !ASC.IsValid()) return;
	FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
	Context.AddSourceObject(this);
	const bool bPercent = State.ValueMode == EASModuleValueMode::PercentOfBase;
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(bPercent ? UASModulePercentStatEffect::StaticClass() : UASModuleStatEffect::StaticClass(), 1.0f, Context);
	if (!Spec.IsValid()) return;
	const float Magnitude = State.Value * FMath::Max(1, State.Stacks) * State.AllyScale;
	if (bPercent) UASModulePercentStatEffect::SetPercent(*Spec.Data, State.Rule.Stat, Magnitude);
	else UASModuleStatEffect::SetMagnitude(*Spec.Data, State.Rule.Stat, Magnitude);
	State.Buff = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data);
}

void UASModuleReactionRuntime::ClampResources()
{
	if (!ASC.IsValid()) return;
	const auto Clamp = [this](FGameplayAttribute Current, FGameplayAttribute Maximum)
	{
		const float Value = ASC->GetNumericAttribute(Current);
		const float Clamped = FMath::Clamp(Value, 0.0f, FMath::Max(0.0f, ASC->GetNumericAttribute(Maximum)));
		if (Value != Clamped) ASC->SetNumericAttributeBase(Current, Clamped);
	};
	Clamp(UASHealthAttributeSet::GetHealthAttribute(), UASHealthAttributeSet::GetMaxHealthAttribute());
	Clamp(UASPlayerAttributeSet::GetManaAttribute(), UASPlayerAttributeSet::GetMaxManaAttribute());
	Clamp(UASPlayerAttributeSet::GetStaminaAttribute(), UASPlayerAttributeSet::GetMaxStaminaAttribute());
}

void UASModuleReactionRuntime::RemoveBuff(FReactionState& State)
{
	TGuardValue<bool> Guard(bDispatching, true);
	if (State.Buff.IsValid() && ASC.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(State.Buff);
		State.Buff.Invalidate();
		ClampResources();
	}
}

void UASModuleReactionRuntime::Dispatch(EASModuleTrigger Trigger)
{
	if (bDispatching || !CanReact()) return;
	TGuardValue<bool> Guard(bDispatching, true);
	const double Now = GetWorld()->GetTimeSeconds();
	for (FReactionState& State : States)
	{
		if (State.Rule.Trigger != Trigger || Now < State.ReadyAt || !MatchesRule(State)) continue;
		const EASModuleAction Action = State.Rule.Action;
		if (Action == EASModuleAction::NextBasicAttackDamage || Action == EASModuleAction::ReduceEnemyDamage)
		{
			State.ReadyAt = Now + State.Rule.Cooldown;
			State.ExpiresAt = Now + State.Rule.Duration;
			continue;
		}
		const float Amount = Action == EASModuleAction::StatBonus || IsAllyRecovery(Action)
			? State.Value : RecoveryAmount(State, ASC.Get());
		if (Amount <= 0.0f) continue;
		if (Now >= State.ExpiresAt) { RemoveBuff(State); State.Stacks = 0; State.BarrierRemaining = 0.0f; }
		State.ReadyAt = Now + State.Rule.Cooldown;
		State.StartedAt = Now;
		State.ExpiresAt = Now + State.Rule.Duration;
		State.ArmedHitSerial = HitSerial;
		if (State.Rule.Action == EASModuleAction::StatBonus || State.Rule.Action == EASModuleAction::Barrier)
		{
			const int32 NewStacks = FMath::Min(State.Stacks + 1, State.Rule.MaxStacks);
			if (NewStacks != State.Stacks) RemoveBuff(State);
			State.Stacks = NewStacks;
		}
		if (State.Rule.Action == EASModuleAction::StatBonus) ApplyBuff(State);
		else if (State.Rule.Action == EASModuleAction::Barrier)
			State.BarrierRemaining = FMath::Min(Amount * State.Stacks, State.BarrierRemaining + Amount);
		else if (!IsRegeneration(State.Rule.Action))
		{
			if (IsAllyRecovery(Action)) RestoreAllies(State, 1.0f);
			else
			{
				EASModuleAction Resource = State.Rule.Action;
				if (Resource == EASModuleAction::RestoreRecentDamage) Resource = EASModuleAction::RestoreHealth;
				if (Resource == EASModuleAction::RefundMana) Resource = EASModuleAction::RestoreMana;
				if (Resource == EASModuleAction::RefundStamina) Resource = EASModuleAction::RestoreStamina;
				UASModuleResourceEffect::Restore(ASC.Get(), this, Resource, Amount);
			}
			if (State.Rule.Action == EASModuleAction::RefundMana) State.RefundedManaSerial = ManaSerial;
			if (State.Rule.Action == EASModuleAction::RefundStamina) State.RefundedStaminaSerial = StaminaSerial;
		}
	}
}

void UASModuleReactionRuntime::RefreshContinuous()
{
	for (FReactionState& State : States)
	{
		if (State.Rule.Trigger != EASModuleTrigger::WhileCondition) continue;
		const bool bMatches = MatchesRule(State);
		if (State.Rule.Action != EASModuleAction::StatBonus) continue;
		const int32 Scale = State.Rule.ScaleWithAllies ? FMath::Min(3, CountNearbyAllies()) : 1;
		if (Scale != State.AllyScale) { RemoveBuff(State); State.AllyScale = Scale; }
		if (bMatches && Scale > 0) ApplyBuff(State);
		else RemoveBuff(State);
	}
}

void UASModuleReactionRuntime::OnStatusTagChanged(FGameplayTag Tag, int32 Count)
{
	RefreshContinuous();
	if (!CanReact())
		for (FReactionState& State : States) { RemoveBuff(State); State.ExpiresAt = 0.0; State.Stacks = 0; State.BarrierRemaining = 0.0f; }
}

void UASModuleReactionRuntime::Tick()
{
	if (!GetWorld() || !ASC.IsValid()) { Stop(); return; }
	const double Now = GetWorld()->GetTimeSeconds();
	const double PreviousTick = LastTick;
	LastTick = Now;
	if (!CanReact())
	{
		for (FReactionState& State : States) { RemoveBuff(State); State.ExpiresAt = 0.0; State.Stacks = 0; State.BarrierRemaining = 0.0f; }
		return;
	}
	if (bInCombat && Now - FMath::Max(LastHit, LastHurt) >= 5.0) { bInCombat = false; Dispatch(EASModuleTrigger::CombatEnd); }
	const bool bNowMoving = ASC->GetAvatarActor()->GetVelocity().SizeSquared2D() > 100.0f;
	if (bNowMoving != bMoving) { bMoving = bNowMoving; Dispatch(bMoving ? EASModuleTrigger::MoveStart : EASModuleTrigger::MoveStop); }
	RefreshContinuous();
	for (FReactionState& State : States)
	{
		const bool bContinuous = State.Rule.Trigger == EASModuleTrigger::WhileCondition;
		if (IsRegeneration(State.Rule.Action))
		{
			const double Until = bContinuous ? Now : FMath::Min(Now, State.ExpiresAt);
			const double From = bContinuous ? PreviousTick : FMath::Max(PreviousTick, State.StartedAt);
			if (Until > From && (!bContinuous || MatchesRule(State)))
			{
				const float Elapsed = static_cast<float>(Until - From);
				if (IsAllyRecovery(State.Rule.Action)) RestoreAllies(State, Elapsed);
				else UASModuleResourceEffect::Restore(ASC.Get(), this, State.Rule.Action, RecoveryAmount(State, ASC.Get()) * Elapsed);
			}
		}
		if (!bContinuous && Now >= State.ExpiresAt) { RemoveBuff(State); State.Stacks = 0; State.BarrierRemaining = 0.0f; }
	}
}

void UASModuleReactionRuntime::TouchCombat()
{
	if (!bInCombat) { bInCombat = true; Dispatch(EASModuleTrigger::CombatStart); }
}

void UASModuleReactionRuntime::OnKill(const FGameplayEventData* Payload)
{
	if (!CanReact()) return;
	const double Now = GetWorld()->GetTimeSeconds();
	StreakKills = Now - LastKill <= 5.0 ? StreakKills + 1 : 1;
	LastKill = Now;
	Dispatch(EASModuleTrigger::Kill);
	if (StreakKills >= 3) { StreakKills = 0; Dispatch(EASModuleTrigger::KillStreak); }
}

void UASModuleReactionRuntime::OnHit(const FGameplayEventData* Payload)
{
	if (!CanReact()) return;
	const double Now = GetWorld()->GetTimeSeconds();
	const AActor* Target = Payload ? Payload->Target.Get() : nullptr;
	if (Payload && (!Target || Target->IsA<AASMonsterCharacter>()
		|| Target->GetClass()->ImplementsInterface(UASMonsterDamageable::StaticClass())))
		LastEnemyCombat = Now;
	++HitSerial;
	ComboHits = Now - LastHit <= 2.0 ? ComboHits + 1 : 1;
	LastHit = Now;
	TouchCombat();
	Dispatch(EASModuleTrigger::Hit);
	if (ComboHits >= 3) { ComboHits = 0; Dispatch(EASModuleTrigger::ComboHit); }
	if (Now - LastDodge <= 2.0) { LastDodge = Now - 100.0; Dispatch(EASModuleTrigger::HitAfterDodge); }
	if (Now - LastHurt <= 3.0) Dispatch(EASModuleTrigger::HitAfterDamage);
	for (FReactionState& State : States)
		if (State.Rule.ConsumeOnHit && State.ArmedHitSerial < HitSerial && State.Buff.IsValid())
			{ RemoveBuff(State); State.Stacks = 0; }
	RefreshContinuous();
}

void UASModuleReactionRuntime::OnAttributeChanged(const FOnAttributeChangeData& Data)
{
	if (bDispatching || Data.NewValue >= Data.OldValue || !CanReact()) return;
	const bool bHealth = Data.Attribute == UASHealthAttributeSet::GetHealthAttribute();
	// 구역 효과(사막 더위 등)가 줄인 스태미나·마나는 소비가 아니다.
	if (!bHealth && Data.GEModData && Data.GEModData->EffectSpec.GetDynamicAssetTags().HasTag(ZoneEffectTag)) return;
	const bool bMana = Data.Attribute == UASPlayerAttributeSet::GetManaAttribute();
	if (bHealth)
	{
		LastHurt = GetWorld()->GetTimeSeconds();
		RecentDamage = Data.OldValue - Data.NewValue;
		TouchCombat();
		Dispatch(EASModuleTrigger::DamageTaken);
		if (Data.GEModData && IsEnemyDamage(Data.GEModData->EffectSpec))
		{
			LastEnemyCombat = LastHurt;
			Dispatch(EASModuleTrigger::EnemyDamageTaken);
		}
	}
	else
	{
		if (bMana) { RecentManaSpent = Data.OldValue - Data.NewValue; LastManaSpentAt = GetWorld()->GetTimeSeconds(); ++ManaSerial; }
		else { RecentStaminaSpent = Data.OldValue - Data.NewValue; LastStaminaSpentAt = GetWorld()->GetTimeSeconds(); ++StaminaSerial; }
		Dispatch(bMana ? EASModuleTrigger::ManaSpent : EASModuleTrigger::StaminaSpent);
	}
	RefreshContinuous();
}

bool UASModuleReactionRuntime::HasInput(const UGameplayAbility* Ability, const FGameplayTag& Input) const
{
	if (!Ability || !ASC.IsValid()) return false;
	const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Ability->GetCurrentAbilitySpecHandle());
	return Ability->GetAssetTags().HasTagExact(Input) || (Spec && Spec->GetDynamicSpecSourceTags().HasTagExact(Input));
}

void UASModuleReactionRuntime::OnAbilityCommitted(UGameplayAbility* Ability)
{
	if (!CanReact()) return;
	CommittedAbilities.Add(Ability->GetCurrentAbilitySpecHandle());
	if (HasInput(Ability, ASGameplayTags::InputTag_Attack_Primary)) Dispatch(EASModuleTrigger::BasicAttack);
	if (HasInput(Ability, ASGameplayTags::InputTag_Dodge))
	{
		LastDodge = GetWorld()->GetTimeSeconds();
		Dispatch(EASModuleTrigger::Dodge);
	}
	const FGameplayTag Inputs[] = {ASGameplayTags::InputTag_Skill_Q, ASGameplayTags::InputTag_Skill_W, ASGameplayTags::InputTag_Skill_E, ASGameplayTags::InputTag_Skill_R};
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (!HasInput(Ability, Inputs[Index])) continue;
		Dispatch(EASModuleTrigger::Skill);
		Dispatch(static_cast<EASModuleTrigger>(static_cast<uint8>(EASModuleTrigger::SkillQ) + Index));
		break;
	}
	RefreshContinuous();
}

void UASModuleReactionRuntime::OnAbilityEnded(const FAbilityEndedData& Data)
{
	const bool bCommitted = CommittedAbilities.Remove(Data.AbilitySpecHandle) > 0;
	if (!bCommitted || Data.bWasCancelled || !CanReact()) return;
	if (HasInput(Data.AbilityThatEnded, ASGameplayTags::InputTag_Dodge)) Dispatch(EASModuleTrigger::DodgeEnd);
	const FGameplayTag Inputs[] = {ASGameplayTags::InputTag_Skill_Q, ASGameplayTags::InputTag_Skill_W, ASGameplayTags::InputTag_Skill_E, ASGameplayTags::InputTag_Skill_R};
	for (FGameplayTag Input : Inputs)
	{
		if (HasInput(Data.AbilityThatEnded, Input)) { Dispatch(EASModuleTrigger::SkillEnd); break; }
	}
	RefreshContinuous();
}

void UASModuleReactionRuntime::RestoreAllies(const FReactionState& State, float Scale)
{
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	if (!GameState || !CanReact()) return;
	const EASModuleAction Action = State.Rule.Action;
	const EASModuleAction Resource = Action == EASModuleAction::RestoreAllyHealth || Action == EASModuleAction::RegenerateAllyHealth ? EASModuleAction::RestoreHealth
		: Action == EASModuleAction::RestoreAllyMana || Action == EASModuleAction::RegenerateAllyMana ? EASModuleAction::RestoreMana : EASModuleAction::RestoreStamina;
	for (APlayerState* Player : GameState->PlayerArray)
	{
		const AASPlayerState* Ally = Cast<AASPlayerState>(Player);
		UAbilitySystemComponent* AllyASC = Ally ? Ally->GetAbilitySystemComponent() : nullptr;
		const AActor* Avatar = AllyASC ? AllyASC->GetAvatarActor() : nullptr;
		if (!Avatar || AllyASC == ASC.Get() || AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
			|| AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
			|| AllyASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) <= 0.0f
			|| FVector::DistSquared2D(Avatar->GetActorLocation(), ASC->GetAvatarActor()->GetActorLocation()) > FMath::Square(900.0f)) continue;
		UASModuleResourceEffect::Restore(AllyASC, this, Resource, RecoveryAmount(State, AllyASC) * Scale);
	}
}

float UASModuleReactionRuntime::RecoveryAmount(const FReactionState& State, const UAbilitySystemComponent* Target) const
{
	if (State.ValueMode == EASModuleValueMode::Flat || !Target) return State.Value;
	const double Now = GetWorld()->GetTimeSeconds();
	const auto FromRecentAmount = [&](float RecentAmount, const FGameplayAttribute& Maximum)
	{
		// A temporary maximum increase cannot raise one recovery above its base-resource budget.
		return State.Value * FMath::Min(RecentAmount, FMath::Max(0.0f, Target->GetNumericAttributeBase(Maximum)));
	};
	if (State.Rule.Action == EASModuleAction::RestoreRecentDamage)
		return Now - LastHurt <= State.Rule.MemoryWindow
			? FromRecentAmount(RecentDamage, UASHealthAttributeSet::GetMaxHealthAttribute()) : 0.0f;
	if (State.Rule.Action == EASModuleAction::RefundMana)
		return State.RefundedManaSerial != ManaSerial && Now - LastManaSpentAt <= State.Rule.MemoryWindow
			? FromRecentAmount(RecentManaSpent, UASPlayerAttributeSet::GetMaxManaAttribute()) : 0.0f;
	if (State.Rule.Action == EASModuleAction::RefundStamina)
		return State.RefundedStaminaSerial != StaminaSerial && Now - LastStaminaSpentAt <= State.Rule.MemoryWindow
			? FromRecentAmount(RecentStaminaSpent, UASPlayerAttributeSet::GetMaxStaminaAttribute()) : 0.0f;
	FGameplayAttribute Maximum;
	switch (State.Rule.Action)
	{
	case EASModuleAction::RestoreHealth: case EASModuleAction::RegenerateHealth: case EASModuleAction::RestoreAllyHealth:
	case EASModuleAction::Barrier: case EASModuleAction::RegenerateAllyHealth:
		Maximum = UASHealthAttributeSet::GetMaxHealthAttribute(); break;
	case EASModuleAction::RestoreMana: case EASModuleAction::RegenerateMana: case EASModuleAction::RestoreAllyMana:
	case EASModuleAction::RegenerateAllyMana:
		Maximum = UASPlayerAttributeSet::GetMaxManaAttribute(); break;
	default: Maximum = UASPlayerAttributeSet::GetMaxStaminaAttribute(); break;
	}
	return State.Value * FMath::Max(0.0f, Target->GetNumericAttributeBase(Maximum));
}

bool UASModuleReactionRuntime::MatchesRule(FReactionState& State)
{
	if (!Matches(State.Rule.Condition) || !Matches(State.Rule.SecondaryCondition)) { State.ConditionSince = -1.0; return false; }
	const double Now = GetWorld()->GetTimeSeconds();
	if (State.ConditionSince < 0.0) State.ConditionSince = Now;
	return Now - State.ConditionSince >= State.Rule.Warmup;
}

int32 UASModuleReactionRuntime::CountNearbyAllies() const
{
	int32 Count = 0;
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!State || !ASC.IsValid() || !ASC->GetAvatarActor()) return 0;
	for (APlayerState* Player : State->PlayerArray)
	{
		const AASPlayerState* Ally = Cast<AASPlayerState>(Player);
		const UAbilitySystemComponent* AllyASC = Ally ? Ally->GetAbilitySystemComponent() : nullptr;
		const AActor* Avatar = AllyASC ? AllyASC->GetAvatarActor() : nullptr;
		if (Avatar && AllyASC != ASC.Get() && !AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
			&& !AllyASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed)
			&& AllyASC->GetNumericAttribute(UASHealthAttributeSet::GetHealthAttribute()) > 0.0f
			&& FVector::DistSquared2D(Avatar->GetActorLocation(), ASC->GetAvatarActor()->GetActorLocation()) <= FMath::Square(900.0f)) ++Count;
	}
	return Count;
}

float UASModuleReactionRuntime::ConsumeBasicAttackDamageBonus()
{
	if (!CanReact()) return 0.0f;
	const double Now = GetWorld()->GetTimeSeconds();
	for (FReactionState& State : States)
	{
		if (State.Rule.Action != EASModuleAction::NextBasicAttackDamage || Now >= State.ExpiresAt) continue;
		State.ExpiresAt = 0.0;
		return State.Value;
	}
	return 0.0f;
}

float UASModuleReactionRuntime::AbsorbDamage(float Damage, const FGameplayEffectSpec& Spec)
{
	if (!FMath::IsFinite(Damage) || Damage <= 0.0f || !CanReact()) return Damage;
	const double Now = GetWorld()->GetTimeSeconds();
	for (const FReactionState& State : States)
		if (State.Rule.Action == EASModuleAction::ReduceEnemyDamage && Now < State.ExpiresAt && IsEnemyDamage(Spec))
			Damage *= 1.0f - State.Value;
	for (FReactionState& State : States)
	{
		if (State.Rule.Action != EASModuleAction::Barrier || Now >= State.ExpiresAt) continue;
		const float Absorbed = FMath::Min(Damage, State.BarrierRemaining);
		State.BarrierRemaining -= Absorbed; Damage -= Absorbed;
		if (Damage <= 0.0f) break;
	}
	return Damage;
}
