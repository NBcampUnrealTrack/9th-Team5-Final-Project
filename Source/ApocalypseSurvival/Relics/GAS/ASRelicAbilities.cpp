#include "Relics/GAS/ASRelicAbilities.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "Items/GAS/ASItemEffects.h"
#include "Relics/ASRelicComponent.h"
#include "Relics/ASRelicTags.h"
#include "Relics/GAS/ASRelicEffects.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"

// ═════════════════════════════════════════════════════════════
// 베이스
// ═════════════════════════════════════════════════════════════

UASRelicPassiveAbility::UASRelicPassiveAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	// 유물은 장착된 동안 계속 켜져 있어야 하므로 사망 시 일괄 취소 대상에서 뺀다.
	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(ASGameplayTags::Ability_Behavior_SurvivesDeath);
	AssetTags.AddTag(ASRelicTags::Ability_Relic);
	SetAssetTags(AssetTags);
}

void UASRelicPassiveAbility::OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnGiveAbility(ActorInfo, Spec);
	TryActivatePassive(ActorInfo, Spec);
}

void UASRelicPassiveAbility::OnAvatarSet(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	Super::OnAvatarSet(ActorInfo, Spec);
	TryActivatePassive(ActorInfo, Spec);
}

void UASRelicPassiveAbility::TryActivatePassive(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) const
{
	if (ActorInfo && ActorInfo->IsNetAuthority() && !Spec.IsActive() && ActorInfo->AbilitySystemComponent.IsValid())
	{
		ActorInfo->AbilitySystemComponent->TryActivateAbility(Spec.Handle);
	}
}

void UASRelicPassiveAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	bRelicRunning = true;
	RelicLog(FString::Printf(TEXT("GA 활성화: %s"), *GetClass()->GetName()), FColor::White);
	OnRelicStart();
}

void UASRelicPassiveAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (bRelicRunning)
	{
		bRelicRunning = false;
		OnRelicStop();

		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearAllTimersForObject(this);
		}
		if (UAbilitySystemComponent* ASC = GetRelicASC())
		{
			for (const FActiveGameplayEffectHandle& EffectHandle : AppliedEffects)
			{
				if (EffectHandle.IsValid())
				{
					ASC->RemoveActiveGameplayEffect(EffectHandle);
				}
			}
		}
		AppliedEffects.Reset();
		RelicLog(FString::Printf(TEXT("GA 종료: %s"), *GetClass()->GetName()), FColor::White);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

FActiveGameplayEffectHandle UASRelicPassiveAbility::ApplyRelicEffect(TSubclassOf<UGameplayEffect> EffectClass,
	const float Magnitude, const float Duration, const float Range)
{
	if (!EffectClass || !CurrentActorInfo)
	{
		return FActiveGameplayEffectHandle();
	}

	FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(EffectClass, 1.0f);
	if (!Spec.IsValid())
	{
		return FActiveGameplayEffectHandle();
	}
	Spec.Data->SetSetByCallerMagnitude(ASRelicTags::Data_Magnitude, Magnitude);
	Spec.Data->SetSetByCallerMagnitude(ASRelicTags::Data_Range, Range);
	if (Duration > 0.0f)
	{
		Spec.Data->SetDuration(Duration, true);
	}

	const FActiveGameplayEffectHandle Handle =
		ApplyGameplayEffectSpecToOwner(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, Spec);
	if (Handle.IsValid())
	{
		AppliedEffects.Add(Handle);
	}
	return Handle;
}

void UASRelicPassiveAbility::RemoveRelicEffect(FActiveGameplayEffectHandle& Handle)
{
	if (Handle.IsValid())
	{
		const FActiveGameplayEffectHandle ToRemove = Handle;
		Handle.Invalidate();
		AppliedEffects.Remove(ToRemove);
		if (UAbilitySystemComponent* ASC = GetRelicASC())
		{
			ASC->RemoveActiveGameplayEffect(ToRemove);
		}
	}
}

void UASRelicPassiveAbility::BindEffectRemoved(const FActiveGameplayEffectHandle& Handle, TFunction<void()> Callback)
{
	UAbilitySystemComponent* ASC = GetRelicASC();
	if (!ASC || !Handle.IsValid())
	{
		return;
	}
	if (FOnActiveGameplayEffectRemoved_Info* Delegate = ASC->OnGameplayEffectRemoved_InfoDelegate(Handle))
	{
		Delegate->AddWeakLambda(this, [Callback = MoveTemp(Callback)](const FGameplayEffectRemovalInfo&)
		{
			Callback();
		});
	}
}

UAbilityTask_WaitGameplayEvent* UASRelicPassiveAbility::WaitRelicEvent(const FGameplayTag& EventTag)
{
	return UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, EventTag, nullptr, /*OnlyTriggerOnce*/ false, /*OnlyMatchExact*/ true);
}

void UASRelicPassiveAbility::SetRelicTag(const FGameplayTag& Tag, const bool bActive) const
{
	SetRelicTagCount(Tag, bActive ? 1 : 0);
}

void UASRelicPassiveAbility::SetRelicTagCount(const FGameplayTag& Tag, const int32 Count) const
{
	UAbilitySystemComponent* ASC = GetRelicASC();
	if (ASC && Tag.IsValid() && ASC->GetTagCount(Tag) != Count)
	{
		ASC->SetLooseGameplayTagCount(Tag, FMath::Max(0, Count), EGameplayTagReplicationState::TagAndCountToAll);
	}
}

APawn* UASRelicPassiveAbility::GetRelicPawn() const
{
	return Cast<APawn>(GetAvatarActorFromActorInfo());
}

UAbilitySystemComponent* UASRelicPassiveAbility::GetRelicASC() const
{
	return GetAbilitySystemComponentFromActorInfo();
}

bool UASRelicPassiveAbility::IsOwnerDead() const
{
	const UAbilitySystemComponent* ASC = GetRelicASC();
	return !ASC || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead);
}

double UASRelicPassiveAbility::GetNow() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

void UASRelicPassiveAbility::RelicLog(const FString& Message, const FColor& Color) const
{
	if (const UASRelicComponent* Relics = UASRelicComponent::FindRelicComponent(GetOwningActorFromActorInfo()))
	{
		Relics->RelicLog(Message, Color);
	}
}

// ═════════════════════════════════════════════════════════════
// 1. LowManaSkillDamage
// ═════════════════════════════════════════════════════════════

UASRelicAbility_LowManaSkillDamage::UASRelicAbility_LowManaSkillDamage()
{
	BonusEffect = UASRelicEffect_SkillDamageBonus::StaticClass();
}

void UASRelicAbility_LowManaSkillDamage::OnRelicStart()
{
	if (UAbilitySystemComponent* ASC = GetRelicASC())
	{
		ManaHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetManaAttribute())
			.AddUObject(this, &UASRelicAbility_LowManaSkillDamage::OnManaChanged);
		MaxManaHandle = ASC->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxManaAttribute())
			.AddUObject(this, &UASRelicAbility_LowManaSkillDamage::OnManaChanged);
	}
	Evaluate();
}

void UASRelicAbility_LowManaSkillDamage::OnRelicStop()
{
	if (UAbilitySystemComponent* ASC = GetRelicASC())
	{
		ASC->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetManaAttribute()).Remove(ManaHandle);
		ASC->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetMaxManaAttribute()).Remove(MaxManaHandle);
	}
	ManaHandle.Reset();
	MaxManaHandle.Reset();
	BonusHandle.Invalidate();
	SetRelicTag(ASRelicTags::LowMana, false);
}

void UASRelicAbility_LowManaSkillDamage::OnManaChanged(const FOnAttributeChangeData& /*Data*/)
{
	Evaluate();
}

void UASRelicAbility_LowManaSkillDamage::Evaluate()
{
	const UAbilitySystemComponent* ASC = GetRelicASC();
	if (!ASC)
	{
		return;
	}
	const float Mana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
	const float MaxMana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute());
	const float Ratio = MaxMana > 0.0f ? Mana / MaxMana : 1.0f;
	const bool bLow = Ratio <= ManaThreshold;

	if (bLow && !BonusHandle.IsValid())
	{
		BonusHandle = ApplyRelicEffect(BonusEffect, SkillDamageBonus);
		SetRelicTag(ASRelicTags::LowMana, true);
		RelicLog(FString::Printf(TEXT("[1 저마나] 마나 %.0f/%.0f (%.0f%%) -> 스킬 피해 +%.0f%% GE 적용"),
			Mana, MaxMana, Ratio * 100.0f, SkillDamageBonus * 100.0f), FColor::Blue);
	}
	else if (!bLow && BonusHandle.IsValid())
	{
		RemoveRelicEffect(BonusHandle);
		SetRelicTag(ASRelicTags::LowMana, false);
		RelicLog(FString::Printf(TEXT("[1 저마나] 마나 %.0f/%.0f (%.0f%%) -> 보너스 GE 제거"),
			Mana, MaxMana, Ratio * 100.0f), FColor::Blue);
	}
}

FString UASRelicAbility_LowManaSkillDamage::GetRelicDebugString() const
{
	return FString::Printf(TEXT("1저마나=%s"), BonusHandle.IsValid() ? TEXT("ON") : TEXT("off"));
}

// ═════════════════════════════════════════════════════════════
// 2. ThirdHitBonus
// ═════════════════════════════════════════════════════════════

UASRelicAbility_ThirdHitBonus::UASRelicAbility_ThirdHitBonus()
{
	BonusEffect = UASRelicEffect_FinisherDamageBonus::StaticClass();
}

void UASRelicAbility_ThirdHitBonus::OnRelicStart()
{
	Combo = 0;
	LastFrame = MAX_uint64;
	LastAttackTime = -1.0;
	// 강화타 배율은 어트리뷰트로 두고, "이번 평타가 강화타인지"는 Relic.Buff.ThirdHit 태그로 알린다.
	ApplyRelicEffect(BonusEffect, FinisherDamageBonus);

	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASRelicTags::Event_BasicAttack);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_ThirdHitBonus::OnBasicAttack);
	Task->ReadyForActivation();
}

void UASRelicAbility_ThirdHitBonus::OnRelicStop()
{
	SetRelicTag(ASRelicTags::Buff_ThirdHit, false);
}

void UASRelicAbility_ThirdHitBonus::OnBasicAttack(FGameplayEventData /*Payload*/)
{
	// 샷건 펠릿처럼 한 공격이 같은 프레임에 여러 번 보내면 1타로 친다.
	if (LastFrame == GFrameCounter)
	{
		return;
	}
	LastFrame = GFrameCounter;

	const double Now = GetNow();
	if (LastAttackTime >= 0.0 && ComboResetTime > 0.0f && Now - LastAttackTime > ComboResetTime)
	{
		Combo = 0;
	}
	LastAttackTime = Now;

	const int32 Length = FMath::Max(2, ComboLength);
	Combo = (Combo % Length) + 1;
	const bool bFinisher = Combo == Length;
	SetRelicTag(ASRelicTags::Buff_ThirdHit, bFinisher);

	RelicLog(bFinisher
		? FString::Printf(TEXT("[2 3타] 평타 %d/%d -> 강화타! 피해 +%.0f%%"), Combo, Length, FinisherDamageBonus * 100.0f)
		: FString::Printf(TEXT("[2 3타] 평타 %d/%d"), Combo, Length),
		bFinisher ? FColor::Red : FColor::Silver);
}

FString UASRelicAbility_ThirdHitBonus::GetRelicDebugString() const
{
	return FString::Printf(TEXT("2콤보=%d/%d"), Combo, ComboLength);
}

// ═════════════════════════════════════════════════════════════
// 3. DodgeRestoreMana
// ═════════════════════════════════════════════════════════════

UASRelicAbility_DodgeRestoreMana::UASRelicAbility_DodgeRestoreMana()
{
	RestoreEffect = UASRelicEffect_RestoreMana::StaticClass();
}

void UASRelicAbility_DodgeRestoreMana::OnRelicStart()
{
	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASRelicTags::Event_Dodge);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_DodgeRestoreMana::OnDodge);
	Task->ReadyForActivation();
}

void UASRelicAbility_DodgeRestoreMana::OnDodge(FGameplayEventData /*Payload*/)
{
	UAbilitySystemComponent* ASC = GetRelicASC();
	if (!ASC)
	{
		return;
	}
	const float MaxMana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute());
	const float Amount = MaxMana * RestorePercent + RestoreFlat;
	if (Amount <= 0.0f)
	{
		return;
	}

	const float Before = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
	ApplyRelicEffect(RestoreEffect, Amount); // 즉발 GE (핸들은 무효가 정상)
	const float After = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
	RelicLog(FString::Printf(TEXT("[3 회피] 마나 %.0f -> %.0f (+%.0f, 최대 %.0f) GE 적용"), Before, After, After - Before, MaxMana), FColor::Blue);

	if (RestoreCue.IsValid())
	{
		FGameplayCueParameters Params;
		Params.RawMagnitude = Amount;
		Params.Instigator = GetRelicPawn();
		if (const APawn* Pawn = GetRelicPawn())
		{
			Params.Location = Pawn->GetActorLocation();
		}
		ASC->ExecuteGameplayCue(RestoreCue, Params);
	}
}

// ═════════════════════════════════════════════════════════════
// 4. ContinuousMoveDamage
// ═════════════════════════════════════════════════════════════

UASRelicAbility_ContinuousMoveDamage::UASRelicAbility_ContinuousMoveDamage()
{
	BonusEffect = UASRelicEffect_DamageBonus::StaticClass();
}

void UASRelicAbility_ContinuousMoveDamage::OnRelicStart()
{
	MoveTime = 0.0f;
	StopTime = 0.0f;
	Stacks = 0;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateUObject(this, &UASRelicAbility_ContinuousMoveDamage::TickMove),
			TickInterval, true);
	}
}

void UASRelicAbility_ContinuousMoveDamage::OnRelicStop()
{
	BonusHandle.Invalidate();
	Stacks = 0;
	SetRelicTagCount(ASRelicTags::Stack_Moving, 0);
}

void UASRelicAbility_ContinuousMoveDamage::TickMove()
{
	const APawn* Pawn = GetRelicPawn();
	const bool bMoving = Pawn && !IsOwnerDead() && Pawn->GetVelocity().Size2D() > MovingSpeedThreshold;

	int32 NewStacks = Stacks;
	if (bMoving)
	{
		StopTime = 0.0f;
		MoveTime += TickInterval;
		while (MoveTime >= StackInterval)
		{
			MoveTime -= StackInterval;
			NewStacks = FMath::Min(NewStacks + 1, MaxStacks);
		}
	}
	else
	{
		StopTime += TickInterval;
		if (StopTime >= StopGraceTime)
		{
			NewStacks = 0;
			MoveTime = 0.0f;
		}
	}
	SetStacks(NewStacks);
}

void UASRelicAbility_ContinuousMoveDamage::SetStacks(const int32 NewStacks)
{
	if (NewStacks == Stacks)
	{
		return;
	}
	const int32 Old = Stacks;
	Stacks = NewStacks;

	// 스택이 바뀔 때마다 GE 를 새 수치로 교체한다.
	RemoveRelicEffect(BonusHandle);
	if (Stacks > 0)
	{
		BonusHandle = ApplyRelicEffect(BonusEffect, Stacks * DamageBonusPerStack);
	}
	SetRelicTagCount(ASRelicTags::Stack_Moving, Stacks);

	RelicLog(Stacks > Old
		? FString::Printf(TEXT("[4 이동] 스택 %d -> %d (피해 +%.0f%% GE)"), Old, Stacks, Stacks * DamageBonusPerStack * 100.0f)
		: FString::Printf(TEXT("[4 이동] 정지 -> 스택 %d -> %d"), Old, Stacks), FColor::Green);
}

FString UASRelicAbility_ContinuousMoveDamage::GetRelicDebugString() const
{
	return FString::Printf(TEXT("4이동스택=%d"), Stacks);
}

// ═════════════════════════════════════════════════════════════
// 5. MultiKillBuff
// ═════════════════════════════════════════════════════════════

UASRelicAbility_MultiKillBuff::UASRelicAbility_MultiKillBuff()
{
	BuffEffect = UASRelicEffect_DamageBonusTimed::StaticClass();
}

void UASRelicAbility_MultiKillBuff::OnRelicStart()
{
	KillTimes.Reset();
	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASCombatEvents::EnemyKilled);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_MultiKillBuff::OnEnemyKilled);
	Task->ReadyForActivation();
}

void UASRelicAbility_MultiKillBuff::OnRelicStop()
{
	KillTimes.Reset();
	BuffHandle.Invalidate();
	SetRelicTag(ASRelicTags::Buff_MultiKill, false);
}

void UASRelicAbility_MultiKillBuff::OnEnemyKilled(FGameplayEventData /*Payload*/)
{
	const double Now = GetNow();
	KillTimes.Add(Now);
	KillTimes.RemoveAll([Now, this](const double Time) { return Now - Time > KillWindow; });
	if (UASRelicComponent::GetDebugLevel() >= 2)
	{
		RelicLog(FString::Printf(TEXT("[5 멀티킬] %.0f초 내 처치 %d/%d"), KillWindow, KillTimes.Num(), RequiredKills), FColor::Silver);
	}
	if (KillTimes.Num() < RequiredKills)
	{
		return;
	}
	KillTimes.Reset();

	// 이미 켜져 있으면 새 GE 로 교체(지속시간 갱신). 이전 GE 의 종료 콜백은 무시되도록 핸들을 먼저 비운다.
	FActiveGameplayEffectHandle Old = BuffHandle;
	BuffHandle.Invalidate();
	RemoveRelicEffect(Old);

	BuffHandle = ApplyRelicEffect(BuffEffect, DamageBonus, BuffDuration);
	SetRelicTag(ASRelicTags::Buff_MultiKill, true);
	RelicLog(FString::Printf(TEXT("[5 멀티킬] 버프 발동! %.1f초 동안 피해 +%.0f%% GE"), BuffDuration, DamageBonus * 100.0f), FColor::Red);

	const FActiveGameplayEffectHandle Captured = BuffHandle;
	BindEffectRemoved(BuffHandle, [this, Captured]()
	{
		if (BuffHandle == Captured)
		{
			BuffHandle.Invalidate();
			SetRelicTag(ASRelicTags::Buff_MultiKill, false);
			RelicLog(TEXT("[5 멀티킬] 버프 GE 종료"), FColor::Orange);
		}
	});
}

FString UASRelicAbility_MultiKillBuff::GetRelicDebugString() const
{
	return FString::Printf(TEXT("5멀티킬=%s(최근킬 %d)"), BuffHandle.IsValid() ? TEXT("ON") : TEXT("off"), KillTimes.Num());
}

// ═════════════════════════════════════════════════════════════
// 6. NoKillBonusDamage
// ═════════════════════════════════════════════════════════════

UASRelicAbility_NoKillBonusDamage::UASRelicAbility_NoKillBonusDamage()
{
	BonusEffect = UASRelicEffect_DamageBonus::StaticClass();
}

void UASRelicAbility_NoKillBonusDamage::OnRelicStart()
{
	LastKillTime = GetNow();
	CurrentBonus = 0.0f;

	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASCombatEvents::EnemyKilled);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_NoKillBonusDamage::OnEnemyKilled);
	Task->ReadyForActivation();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateUObject(this, &UASRelicAbility_NoKillBonusDamage::TickBonus),
			1.0f, true);
	}
}

void UASRelicAbility_NoKillBonusDamage::OnRelicStop()
{
	BonusHandle.Invalidate();
	CurrentBonus = 0.0f;
	SetRelicTag(ASRelicTags::Buff_NoKill, false);
}

void UASRelicAbility_NoKillBonusDamage::TickBonus()
{
	const float Elapsed = static_cast<float>(GetNow() - LastKillTime);
	const float Bonus = Elapsed > StartDelay
		? FMath::Min(MaxDamageBonus, FMath::FloorToFloat(Elapsed - StartDelay + KINDA_SMALL_NUMBER) * DamageBonusPerSecond)
		: 0.0f;
	if (!FMath::IsNearlyEqual(Bonus, CurrentBonus))
	{
		ApplyBonus(Bonus);
		RelicLog(FString::Printf(TEXT("[6 미처치] %.0f초 경과 -> 피해 +%.0f%% GE"), Elapsed, Bonus * 100.0f), FColor::Silver);
	}
}

void UASRelicAbility_NoKillBonusDamage::ApplyBonus(const float Bonus)
{
	CurrentBonus = Bonus;
	RemoveRelicEffect(BonusHandle);
	if (Bonus > 0.0f)
	{
		BonusHandle = ApplyRelicEffect(BonusEffect, Bonus);
	}
	SetRelicTag(ASRelicTags::Buff_NoKill, Bonus > 0.0f);
}

void UASRelicAbility_NoKillBonusDamage::OnEnemyKilled(FGameplayEventData /*Payload*/)
{
	if (CurrentBonus > 0.0f)
	{
		RelicLog(FString::Printf(TEXT("[6 미처치] 처치 -> 보너스 +%.0f%% 초기화 (GE 제거)"), CurrentBonus * 100.0f), FColor::Orange);
	}
	LastKillTime = GetNow();
	ApplyBonus(0.0f);
}

FString UASRelicAbility_NoKillBonusDamage::GetRelicDebugString() const
{
	return FString::Printf(TEXT("6미처치=+%.0f%%(%.1fs)"), CurrentBonus * 100.0f, static_cast<float>(GetNow() - LastKillTime));
}

// ═════════════════════════════════════════════════════════════
// 7. TakeDamageAoE
// ═════════════════════════════════════════════════════════════

UASRelicAbility_TakeDamageAoE::UASRelicAbility_TakeDamageAoE()
{
	DamageEffect = UASItemDamageEffect::StaticClass();
}

void UASRelicAbility_TakeDamageAoE::OnRelicStart()
{
	CooldownEndTime = 0.0;
	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASRelicTags::Event_TakeDamage);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_TakeDamageAoE::OnTakeDamage);
	Task->ReadyForActivation();
}

void UASRelicAbility_TakeDamageAoE::OnRelicStop()
{
	SetRelicTag(ASRelicTags::Cooldown_TakeDamage, false);
}

void UASRelicAbility_TakeDamageAoE::OnTakeDamage(FGameplayEventData Payload)
{
	const double Now = GetNow();
	if (Now < CooldownEndTime || IsOwnerDead())
	{
		return;
	}
	CooldownEndTime = Now + ReflectCooldown;
	SetRelicTag(ASRelicTags::Cooldown_TakeDamage, true);
	RelicLog(FString::Printf(TEXT("[7 반사] 피격 %.0f -> 반사 발동 (쿨타임 %.0f초)"), Payload.EventMagnitude, ReflectCooldown), FColor::Red);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CooldownTimer, FTimerDelegate::CreateUObject(this, &UASRelicAbility_TakeDamageAoE::EndCooldown),
			FMath::Max(0.01f, ReflectCooldown), false);
		// 피격은 Mass 처리 중에 들어올 수 있어 Mass 엔티티를 바로 수정하지 않고 다음 틱에 터뜨린다.
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(
			this, &UASRelicAbility_TakeDamageAoE::ExecuteReflect, Payload.EventMagnitude));
	}
}

void UASRelicAbility_TakeDamageAoE::ExecuteReflect(const float DamageTaken)
{
	APawn* Pawn = GetRelicPawn();
	UWorld* World = GetWorld();
	UASCombatTargetSubsystem* CombatTargets = World ? World->GetSubsystem<UASCombatTargetSubsystem>() : nullptr;
	if (!Pawn || !CombatTargets || IsOwnerDead() || !DamageEffect)
	{
		return;
	}

	const float ReflectDamage = FlatDamage + FMath::Max(0.0f, DamageTaken) * DamageTakenRatio;
	FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(DamageEffect, 1.0f);
	if (!Spec.IsValid() || ReflectDamage <= 0.0f)
	{
		return;
	}
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -ReflectDamage);

	FASCombatTargetQuery Query;
	Query.SearchOrigin = Pawn->GetActorLocation();
	Query.SearchRadius = Radius;
	Query.Instigator = Pawn;
	Query.bCanHitPlayers = false;
	const TArray<FGameplayEffectSpecHandle> Specs{ Spec };
	const FASCombatApplyResult Result = CombatTargets->ResolveAndApply(Query, Specs);
	RelicLog(FString::Printf(TEXT("[7 반사] 반경 %.0fcm, 피해 %.0f GE -> Actor %d명 + Mass %d마리 적중"),
		Radius, ReflectDamage, Result.ActorTargets.Num(), Result.NonActorHitCount), FColor::Red);

	if (ReflectCue.IsValid())
	{
		if (UAbilitySystemComponent* ASC = GetRelicASC())
		{
			FGameplayCueParameters Params;
			Params.Location = Pawn->GetActorLocation();
			Params.RawMagnitude = Radius;
			Params.Instigator = Pawn;
			ASC->ExecuteGameplayCue(ReflectCue, Params);
		}
	}
}

void UASRelicAbility_TakeDamageAoE::EndCooldown()
{
	SetRelicTag(ASRelicTags::Cooldown_TakeDamage, false);
	RelicLog(TEXT("[7 반사] 쿨타임 종료 - 다시 발동 가능"), FColor::Orange);
}

FString UASRelicAbility_TakeDamageAoE::GetRelicDebugString() const
{
	return FString::Printf(TEXT("7반사CD=%.1fs"), FMath::Max(0.0, CooldownEndTime - GetNow()));
}

// ═════════════════════════════════════════════════════════════
// 8 / 9. Distance
// ═════════════════════════════════════════════════════════════

void UASRelicAbility_DistanceDamageBase::OnRelicStart()
{
	// 기준 거리와 배율을 어트리뷰트로 올려 두면, 피해 계산이 대상 거리를 재서 적용한다.
	BonusHandle = ApplyRelicEffect(BonusEffect, DamageBonus, 0.0f, DistanceThreshold);
	SetRelicTag(GetStateTag(), true);
	RelicLog(FString::Printf(TEXT("[%s] 기준 %.0fcm, 피해 +%.0f%% GE 적용"), GetLabel(), DistanceThreshold, DamageBonus * 100.0f), FColor::Yellow);
}

void UASRelicAbility_DistanceDamageBase::OnRelicStop()
{
	BonusHandle.Invalidate();
	SetRelicTag(GetStateTag(), false);
}

UASRelicAbility_FarDistanceDamage::UASRelicAbility_FarDistanceDamage()
{
	DistanceThreshold = 700.0f;
	BonusEffect = UASRelicEffect_FarDamage::StaticClass();
}

FGameplayTag UASRelicAbility_FarDistanceDamage::GetStateTag() const
{
	return ASRelicTags::Distance_Far;
}

UASRelicAbility_CloseDistanceDamage::UASRelicAbility_CloseDistanceDamage()
{
	DistanceThreshold = 300.0f;
	BonusEffect = UASRelicEffect_CloseDamage::StaticClass();
}

FGameplayTag UASRelicAbility_CloseDistanceDamage::GetStateTag() const
{
	return ASRelicTags::Distance_Close;
}

// ═════════════════════════════════════════════════════════════
// 10. RandomStatOnKill
// ═════════════════════════════════════════════════════════════

UASRelicAbility_RandomStatOnKill::UASRelicAbility_RandomStatOnKill()
{
	DamageEffect = UASRelicEffect_DamageBonusTimed::StaticClass();
	MoveSpeedEffect = UASRelicEffect_MoveSpeedTimed::StaticClass();
	DamageReductionEffect = UASRelicEffect_DamageReductionTimed::StaticClass();
}

void UASRelicAbility_RandomStatOnKill::OnRelicStart()
{
	ActiveStat = EASRelicRandomStat::None;
	UAbilityTask_WaitGameplayEvent* Task = WaitRelicEvent(ASCombatEvents::EnemyKilled);
	Task->EventReceived.AddDynamic(this, &UASRelicAbility_RandomStatOnKill::OnEnemyKilled);
	Task->ReadyForActivation();
}

void UASRelicAbility_RandomStatOnKill::OnRelicStop()
{
	ActiveStat = EASRelicRandomStat::None;
	BuffHandle.Invalidate();
	SetRelicTag(ASRelicTags::Buff_RandomStat, false);
}

void UASRelicAbility_RandomStatOnKill::OnEnemyKilled(FGameplayEventData /*Payload*/)
{
	if (ActiveStat == EASRelicRandomStat::None)
	{
		const EASRelicRandomStat Rolled = static_cast<EASRelicRandomStat>(FMath::RandRange(
			static_cast<int32>(EASRelicRandomStat::Damage), static_cast<int32>(EASRelicRandomStat::DamageReduction)));
		ApplyStat(Rolled);
	}
	else
	{
		// 켜져 있으면 같은 능력치로 지속시간만 갱신
		ApplyStat(ActiveStat);
		if (UASRelicComponent::GetDebugLevel() >= 2)
		{
			RelicLog(FString::Printf(TEXT("[10 랜덤] 처치 -> 지속시간 %.1f초로 갱신"), BuffDuration), FColor::Silver);
		}
	}
}

void UASRelicAbility_RandomStatOnKill::ApplyStat(const EASRelicRandomStat Stat)
{
	const bool bRefresh = Stat == ActiveStat;
	FActiveGameplayEffectHandle Old = BuffHandle;
	BuffHandle.Invalidate();
	RemoveRelicEffect(Old);

	TSubclassOf<UGameplayEffect> Effect;
	float Magnitude = 0.0f;
	const TCHAR* Label = TEXT("");
	switch (Stat)
	{
	case EASRelicRandomStat::Damage:          Effect = DamageEffect;          Magnitude = DamageBonus;          Label = TEXT("피해"); break;
	case EASRelicRandomStat::MoveSpeed:       Effect = MoveSpeedEffect;       Magnitude = MoveSpeedBonus;       Label = TEXT("이동 속도"); break;
	case EASRelicRandomStat::DamageReduction: Effect = DamageReductionEffect; Magnitude = DamageReductionBonus; Label = TEXT("받는 피해 감소"); break;
	default: return;
	}

	ActiveStat = Stat;
	BuffEndTime = GetNow() + BuffDuration;
	BuffHandle = ApplyRelicEffect(Effect, Magnitude, BuffDuration);
	SetRelicTag(ASRelicTags::Buff_RandomStat, true);
	if (!bRefresh)
	{
		RelicLog(FString::Printf(TEXT("[10 랜덤] %s +%.2f, %.1f초 GE 적용"), Label, Magnitude, BuffDuration), FColor::Magenta);
	}

	const FActiveGameplayEffectHandle Captured = BuffHandle;
	BindEffectRemoved(BuffHandle, [this, Captured]()
	{
		if (BuffHandle == Captured)
		{
			OnBuffEnded();
		}
	});
}

void UASRelicAbility_RandomStatOnKill::OnBuffEnded()
{
	BuffHandle.Invalidate();
	ActiveStat = EASRelicRandomStat::None;
	SetRelicTag(ASRelicTags::Buff_RandomStat, false);
	RelicLog(TEXT("[10 랜덤] 버프 GE 종료 (능력치 자동 원복)"), FColor::Magenta);
}

FString UASRelicAbility_RandomStatOnKill::GetRelicDebugString() const
{
	static const TCHAR* Names[] = { TEXT("off"), TEXT("피해"), TEXT("이속"), TEXT("피해감소") };
	return FString::Printf(TEXT("10랜덤=%s(%.1fs)"), Names[FMath::Clamp(static_cast<int32>(ActiveStat), 0, 3)],
		ActiveStat == EASRelicRandomStat::None ? 0.0 : FMath::Max(0.0, BuffEndTime - GetNow()));
}
