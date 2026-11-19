#include "Relics/ASRelicComponent.h"

#include "AbilitySystemGlobals.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/World.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "GAS/ASAbilityTags.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"
#include "GAS/Attributes/ASHealthAttributeSet.h"
#include "GAS/Attributes/ASPlayerAttributeSet.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "Items/GAS/ASItemEffects.h"
#include "Net/UnrealNetwork.h"
#include "Relics/ASRelicTags.h"
#include "Skills/ASSkillAbility.h"
#include "Skills/ASSkillTags.h"
#include "TimerManager.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/PlayerState.h"

namespace ASRelicPrivate
{
    /** 이 목록에 있는 유물은 C++ 로직만으로 동작하므로 AbilitySet 이 비어 있어도 장착을 허용한다. */
    bool IsCodeDrivenRelic(const FName RelicId)
    {
        return RelicId == ASRelicIds::LowManaSkillDamage
            || RelicId == ASRelicIds::ThirdHitBonus
            || RelicId == ASRelicIds::DodgeRestoreMana
            || RelicId == ASRelicIds::ContinuousMoveDamage
            || RelicId == ASRelicIds::MultiKillBuff
            || RelicId == ASRelicIds::NoKillBonusDamage
            || RelicId == ASRelicIds::TakeDamageAoE
            || RelicId == ASRelicIds::FarDistanceDamage
            || RelicId == ASRelicIds::CloseDistanceDamage
            || RelicId == ASRelicIds::RandomStatOnKill;
    }
}

DEFINE_LOG_CATEGORY_STATIC(LogASRelic, Log, All);

static TAutoConsoleVariable<int32> CVarRelicDebug(
    TEXT("as.Relic.Debug"),
    1,
    TEXT("유물 디버그 로그. 0=끔, 1=유물 이벤트와 유물로 보정된 피해만, 2=보정 없는 피해와 Mass 개별 대상까지 모두"),
    ECVF_Cheat);

int32 UASRelicComponent::GetDebugLevel()
{
#if UE_BUILD_SHIPPING
    return 0;
#else
    return CVarRelicDebug.GetValueOnGameThread();
#endif
}

void UASRelicComponent::RelicLog(const FString& Message, const FColor& Color) const
{
#if !UE_BUILD_SHIPPING
    if (GetDebugLevel() <= 0)
    {
        return;
    }
    const APlayerState* PS = Cast<APlayerState>(GetOwner());
    const FString Who = PS ? PS->GetPlayerName() : GetNameSafe(GetOwner());
    const FString Line = FString::Printf(TEXT("[Relic][%s] %s"), *Who, *Message);
    UE_LOG(LogASRelic, Log, TEXT("%s"), *Line);
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(-1, 4.0f, Color, Line);
    }
#endif
}

UASRelicComponent::UASRelicComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    SetIsReplicatedByDefault(true);
}

void UASRelicComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UASRelicComponent, EquippedRelics, COND_OwnerOnly);
    DOREPLIFETIME_CONDITION(UASRelicComponent, SlotCount, COND_OwnerOnly);
}

void UASRelicComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(ReflectTimerHandle);
    }
    Super::EndPlay(EndPlayReason);
}

// ─────────────────────────────────────────────────────────────
// 조회 헬퍼
// ─────────────────────────────────────────────────────────────

UASRelicComponent* UASRelicComponent::FindRelicComponent(const AActor* Actor)
{
    // 투사체 -> Instigator/Owner -> Pawn -> PlayerState 순으로 올라간다. 깊이는 넉넉히 4단계.
    const AActor* Current = Actor;
    for (int32 Depth = 0; Current && Depth < 4; ++Depth)
    {
        if (const AASPlayerState* PS = Cast<AASPlayerState>(Current))
        {
            return PS->GetRelicComponent();
        }
        if (const APawn* Pawn = Cast<APawn>(Current))
        {
            if (const AASPlayerState* PS = Pawn->GetPlayerState<AASPlayerState>())
            {
                return PS->GetRelicComponent();
            }
            return nullptr; // 몬스터 등 PlayerState 없는 Pawn
        }
        if (const AController* Controller = Cast<AController>(Current))
        {
            const AASPlayerState* PS = Controller->GetPlayerState<AASPlayerState>();
            return PS ? PS->GetRelicComponent() : nullptr;
        }
        Current = Current->GetInstigator() ? static_cast<const AActor*>(Current->GetInstigator()) : Current->GetOwner();
    }
    return nullptr;
}

UASAbilitySystemComponent* UASRelicComponent::GetRelicASC() const
{
    const AASPlayerState* PlayerState = Cast<AASPlayerState>(GetOwner());
    return PlayerState ? PlayerState->GetASAbilitySystemComponent() : nullptr;
}

APawn* UASRelicComponent::GetRelicPawn() const
{
    // 기존 코드의 Cast<ACharacter>(GetOwner()) 는 소유자가 PlayerState 라 항상 실패했다.
    const APlayerState* PlayerState = Cast<APlayerState>(GetOwner());
    return PlayerState ? PlayerState->GetPawn() : nullptr;
}

bool UASRelicComponent::HasServerAuthority() const
{
    return GetOwner() && GetOwner()->HasAuthority();
}

bool UASRelicComponent::HasRelic(const FName RelicId) const
{
    return EquippedRelics.ContainsByPredicate([RelicId](const TObjectPtr<UASRelicDefinition>& R)
    {
        return R && R->RelicId == RelicId;
    });
}

void UASRelicComponent::SetLooseTagActive(const FGameplayTag& Tag, const bool bActive) const
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC || !Tag.IsValid())
    {
        return;
    }
    const bool bHas = ASC->GetTagCount(Tag) > 0;
    if (bActive && !bHas)
    {
        ASC->AddLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
    }
    else if (!bActive && bHas)
    {
        ASC->RemoveLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll);
    }
}

bool UASRelicComponent::IsSkillDamageSpec(const FGameplayEffectSpec& Spec)
{
    const UGameplayAbility* Ability = Spec.GetEffectContext().GetAbility();
    return Ability && Ability->IsA<UASSkillAbility>();
}

// ─────────────────────────────────────────────────────────────
// Tick: 4, 5, 6, 7, 10 타이머
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

    if (!HasServerAuthority() || EquippedRelics.IsEmpty())
    {
        return;
    }

    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC)
    {
        return;
    }

    // [4] 지속 이동 스택
    if (HasRelic(ASRelicIds::ContinuousMoveDamage))
    {
        TickMovingStacks(DeltaTime, *ASC);
    }

    // [5] 멀티킬 버프 지속시간
    if (MultiKillBuffRemaining > 0.0f)
    {
        MultiKillBuffRemaining -= DeltaTime;
        if (MultiKillBuffRemaining <= 0.0f)
        {
            MultiKillBuffRemaining = 0.0f;
            SetLooseTagActive(ASRelicTags::Buff_MultiKill, false);
            RelicLog(TEXT("[5 멀티킬] 버프 종료"), FColor::Orange);
        }
    }

    // [6] 미처치 시간 누적
    if (HasRelic(ASRelicIds::NoKillBonusDamage))
    {
        const float Before = TimeWithoutKill;
        TimeWithoutKill += DeltaTime;
        SetLooseTagActive(ASRelicTags::Buff_NoKill, TimeWithoutKill >= NoKillStartDelay);
        // 1초마다 현재 보너스 출력
        if (FMath::FloorToInt(Before) != FMath::FloorToInt(TimeWithoutKill) && TimeWithoutKill > NoKillStartDelay)
        {
            const float Bonus = FMath::Min(NoKillMaxBonus, (TimeWithoutKill - NoKillStartDelay) * NoKillDamagePerSecond);
            RelicLog(FString::Printf(TEXT("[6 미처치] %.0f초 경과 -> 피해 +%.0f%%"), TimeWithoutKill, Bonus * 100.0f), FColor::Silver);
        }
    }

    // [7] 반사 쿨타임
    if (ReflectCooldownRemaining > 0.0f)
    {
        ReflectCooldownRemaining -= DeltaTime;
        if (ReflectCooldownRemaining <= 0.0f)
        {
            ReflectCooldownRemaining = 0.0f;
            SetLooseTagActive(ASRelicTags::Cooldown_TakeDamage, false);
            RelicLog(TEXT("[7 반사] 쿨타임 종료 - 다시 발동 가능"), FColor::Orange);
        }
    }

    // [10] 랜덤 능력치 지속시간
    if (ActiveRandomStat != EASRelicRandomStat::None)
    {
        RandomStatRemaining -= DeltaTime;
        if (RandomStatRemaining <= 0.0f)
        {
            EndRandomStat();
        }
    }
}

void UASRelicComponent::TickMovingStacks(const float DeltaTime, UASAbilitySystemComponent& ASC)
{
    const APawn* Pawn = GetRelicPawn();
    const bool bMoving = Pawn && Pawn->GetVelocity().Size2D() > MovingSpeedThreshold
        && !ASC.HasMatchingGameplayTag(ASGameplayTags::State_Dead);

    if (bMoving)
    {
        MoveStopTimer = 0.0f;
        MoveTimer += DeltaTime;
        while (MoveTimer >= MovingStackInterval)
        {
            MoveTimer -= MovingStackInterval;
            MoveStack = FMath::Min(MoveStack + 1, MovingMaxStacks);
        }
    }
    else
    {
        // 순간적인 정지(방향 전환, 공격 모션)에 스택이 바로 날아가지 않게 유예를 둔다.
        MoveStopTimer += DeltaTime;
        if (MoveStopTimer >= MovingStopGraceTime)
        {
            MoveStack = 0;
            MoveTimer = 0.0f;
        }
    }

    // 태그 카운트 = 스택 수 (UI 가 GetTagCount 로 스택 표시 가능)
    const int32 CurrentCount = ASC.GetTagCount(ASRelicTags::Stack_Moving);
    if (CurrentCount != MoveStack)
    {
        RelicLog(MoveStack > CurrentCount
            ? FString::Printf(TEXT("[4 이동] 스택 %d -> %d (피해 +%.0f%%)"), CurrentCount, MoveStack, MoveStack * MovingDamagePerStack * 100.0f)
            : FString::Printf(TEXT("[4 이동] 정지 -> 스택 초기화 (%d -> 0)"), CurrentCount), FColor::Green);
        ASC.SetLooseGameplayTagCount(ASRelicTags::Stack_Moving, MoveStack, EGameplayTagReplicationState::TagAndCountToAll);
    }
}

// ─────────────────────────────────────────────────────────────
// 장착 / 해제
// ─────────────────────────────────────────────────────────────

bool UASRelicComponent::EquipRelic(UASRelicDefinition* Definition, FString& OutError)
{
    OutError.Reset();
    if (!HasServerAuthority())
    {
        OutError = TEXT("Relics can only be equipped by the server.");
        return false;
    }
    if (!IsValid(Definition) || Definition->RelicId.IsNone())
    {
        OutError = TEXT("The relic definition is invalid or has no RelicId.");
        return false;
    }

    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC)
    {
        OutError = TEXT("The owning PlayerState has no Ability System Component.");
        return false;
    }
    if (EquippedRelics.Contains(Definition) || HasRelic(Definition->RelicId))
    {
        OutError = TEXT("This relic is already equipped.");
        return false;
    }
    if (EquippedRelics.Num() >= SlotCount && !bDebugIgnoreSlotLimit)
    {
        OutError = TEXT("There are no free relic slots.");
        return false;
    }

    const bool bCodeDriven = ASRelicPrivate::IsCodeDrivenRelic(Definition->RelicId);
    const UASAbilitySet* AbilitySet = Definition->AbilitySet;
    const bool bHasAbilitySetContent = AbilitySet
        && (!AbilitySet->GetGrantedAbilities().IsEmpty() || !AbilitySet->GetGrantedEffects().IsEmpty());
    if (!bCodeDriven && !bHasAbilitySetContent)
    {
        OutError = TEXT("The relic has no GameplayEffects or GameplayAbilities configured in its AbilitySet.");
        return false;
    }

    FASAppliedRelic& Applied = AppliedRelics.AddDefaulted_GetRef();
    Applied.Definition = Definition;
    if (bHasAbilitySetContent)
    {
        AbilitySet->GiveToAbilitySystem(ASC, &Applied.GrantedHandles, this);
        if (Applied.GrantedHandles.IsEmpty() && !bCodeDriven)
        {
            OutError = FString::Printf(TEXT("AbilitySet for relic %s did not grant any GAS entries."), *Definition->RelicId.ToString());
            AppliedRelics.Pop();
            return false;
        }
    }

    EquippedRelics.Add(Definition);

    // 유물별 초기화
    const FName Id = Definition->RelicId;
    if (Id == ASRelicIds::LowManaSkillDamage)
    {
        ManaChangedDelegateHandle = ASC->GetGameplayAttributeValueChangeDelegate(
            UASPlayerAttributeSet::GetManaAttribute()).AddUObject(this, &UASRelicComponent::CheckManaThresholdForRelic);
        CheckManaThresholdForRelic(FOnAttributeChangeData());
    }
    else if (Id == ASRelicIds::ThirdHitBonus)
    {
        BasicAttackCombo = 0;
        LastBasicAttackFrame = MAX_uint64;
    }
    else if (Id == ASRelicIds::NoKillBonusDamage)
    {
        TimeWithoutKill = 0.0f;
    }

    RelicLog(FString::Printf(TEXT("장착: %s (%d/%d)"), *Id.ToString(), EquippedRelics.Num(), SlotCount), FColor::White);
    GetOwner()->ForceNetUpdate();
    OnRelicLoadoutChanged.Broadcast();
    return true;
}

bool UASRelicComponent::UnequipRelic(const FName RelicId)
{
    if (!HasServerAuthority() || RelicId.IsNone()) return false;
    const int32 Index = EquippedRelics.IndexOfByPredicate(
        [RelicId](const TObjectPtr<UASRelicDefinition>& Definition)
        {
            return Definition && Definition->RelicId == RelicId;
        });
    if (Index == INDEX_NONE) return false;

    RemoveAppliedRelic(RelicId);
    EquippedRelics.RemoveAt(Index);
    RelicLog(FString::Printf(TEXT("해제: %s"), *RelicId.ToString()), FColor::White);
    GetOwner()->ForceNetUpdate();
    OnRelicLoadoutChanged.Broadcast();
    return true;
}

bool UASRelicComponent::SetSlotCount(const int32 NewSlotCount)
{
    if (!HasServerAuthority()
        || NewSlotCount < DefaultSlotCount || NewSlotCount > MaximumSlotCount
        || (NewSlotCount < EquippedRelics.Num() && !bDebugIgnoreSlotLimit)) return false;
    if (SlotCount == NewSlotCount) return true;

    SlotCount = NewSlotCount;
    GetOwner()->ForceNetUpdate();
    OnRelicLoadoutChanged.Broadcast();
    return true;
}

void UASRelicComponent::RemoveAppliedRelic(const FName RelicId)
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    for (int32 Index = AppliedRelics.Num() - 1; Index >= 0; --Index)
    {
        FASAppliedRelic& Applied = AppliedRelics[Index];
        if (!Applied.Definition || Applied.Definition->RelicId != RelicId) continue;

        if (ASC)
        {
            Applied.GrantedHandles.TakeFromAbilitySystem(ASC);
        }
        AppliedRelics.RemoveAt(Index);
        break;
    }
    CleanupRelicRuntimeState(RelicId);
}

void UASRelicComponent::CleanupRelicRuntimeState(const FName RelicId)
{
    UASAbilitySystemComponent* ASC = GetRelicASC();

    if (RelicId == ASRelicIds::LowManaSkillDamage)
    {
        if (ASC && ManaChangedDelegateHandle.IsValid())
        {
            ASC->GetGameplayAttributeValueChangeDelegate(UASPlayerAttributeSet::GetManaAttribute()).Remove(ManaChangedDelegateHandle);
        }
        ManaChangedDelegateHandle.Reset();
        SetLooseTagActive(ASRelicTags::LowMana, false);
    }
    else if (RelicId == ASRelicIds::ThirdHitBonus)
    {
        BasicAttackCombo = 0;
        LastBasicAttackFrame = MAX_uint64;
        SetLooseTagActive(ASRelicTags::Buff_ThirdHit, false);
    }
    else if (RelicId == ASRelicIds::ContinuousMoveDamage)
    {
        MoveStack = 0;
        MoveTimer = 0.0f;
        MoveStopTimer = 0.0f;
        if (ASC)
        {
            ASC->SetLooseGameplayTagCount(ASRelicTags::Stack_Moving, 0, EGameplayTagReplicationState::TagAndCountToAll);
        }
    }
    else if (RelicId == ASRelicIds::MultiKillBuff)
    {
        RecentKillTimes.Reset();
        MultiKillBuffRemaining = 0.0f;
        SetLooseTagActive(ASRelicTags::Buff_MultiKill, false);
    }
    else if (RelicId == ASRelicIds::NoKillBonusDamage)
    {
        TimeWithoutKill = 0.0f;
        SetLooseTagActive(ASRelicTags::Buff_NoKill, false);
    }
    else if (RelicId == ASRelicIds::TakeDamageAoE)
    {
        ReflectCooldownRemaining = 0.0f;
        if (UWorld* World = GetWorld())
        {
            World->GetTimerManager().ClearTimer(ReflectTimerHandle);
        }
        SetLooseTagActive(ASRelicTags::Cooldown_TakeDamage, false);
    }
    else if (RelicId == ASRelicIds::RandomStatOnKill)
    {
        EndRandomStat();
    }
}

void UASRelicComponent::ResetForNewMatch()
{
    if (!HasServerAuthority()) return;

    if (UASAbilitySystemComponent* ASC = GetRelicASC())
    {
        for (FASAppliedRelic& Applied : AppliedRelics)
        {
            Applied.GrantedHandles.TakeFromAbilitySystem(ASC);
        }
    }

    // 장착 여부와 상관없이 모든 유물 런타임 상태/태그를 정리한다.
    const FName AllIds[] = {
        ASRelicIds::LowManaSkillDamage, ASRelicIds::ThirdHitBonus, ASRelicIds::DodgeRestoreMana,
        ASRelicIds::ContinuousMoveDamage, ASRelicIds::MultiKillBuff, ASRelicIds::NoKillBonusDamage,
        ASRelicIds::TakeDamageAoE, ASRelicIds::FarDistanceDamage, ASRelicIds::CloseDistanceDamage,
        ASRelicIds::RandomStatOnKill };
    for (const FName& Id : AllIds)
    {
        CleanupRelicRuntimeState(Id);
    }

    AppliedRelics.Reset();
    EquippedRelics.Reset();
    SlotCount = DefaultSlotCount;
    GetOwner()->ForceNetUpdate();
    OnRelicLoadoutChanged.Broadcast();
}

TArray<UASRelicDefinition*> UASRelicComponent::GetEquippedRelics() const
{
    TArray<UASRelicDefinition*> Result;
    Result.Reserve(EquippedRelics.Num());
    for (const TObjectPtr<UASRelicDefinition>& Definition : EquippedRelics)
    {
        Result.Add(Definition.Get());
    }
    return Result;
}

void UASRelicComponent::OnRep_EquippedRelics()
{
    OnRelicLoadoutChanged.Broadcast();
}

// ─────────────────────────────────────────────────────────────
// [1] 저마나 스킬 피해
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::CheckManaThresholdForRelic(const FOnAttributeChangeData& /*Data*/)
{
    const UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC || !HasServerAuthority()) return;

    const float CurrentMana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
    const float MaxMana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute());
    const float ManaPercent = (MaxMana > 0.f) ? (CurrentMana / MaxMana) : 1.f;

    const bool bWasLow = ASC->GetTagCount(ASRelicTags::LowMana) > 0;
    const bool bIsLow = ManaPercent <= LowManaThreshold;
    if (bWasLow != bIsLow)
    {
        RelicLog(FString::Printf(TEXT("[1 저마나] 마나 %.0f/%.0f (%.0f%%) -> 스킬 피해 보너스 %s"),
            CurrentMana, MaxMana, ManaPercent * 100.0f, bIsLow ? TEXT("ON") : TEXT("OFF")), FColor::Blue);
    }
    SetLooseTagActive(ASRelicTags::LowMana, bIsLow);
}

// ─────────────────────────────────────────────────────────────
// [2] 3번째 평타
// ─────────────────────────────────────────────────────────────

float UASRelicComponent::ConsumeBasicAttackMultiplier()
{
    if (!HasServerAuthority() || !HasRelic(ASRelicIds::ThirdHitBonus))
    {
        return 1.0f;
    }

    // 샷건처럼 한 번의 공격이 같은 프레임에 스펙을 여러 번 만드는 경우 1타로 취급한다.
    if (LastBasicAttackFrame == GFrameCounter)
    {
        return LastBasicAttackMultiplier;
    }

    const UWorld* World = GetWorld();
    const double Now = World ? World->GetTimeSeconds() : 0.0;
    if (LastBasicAttackTime >= 0.0 && ThirdHitComboResetTime > 0.0f && Now - LastBasicAttackTime > ThirdHitComboResetTime)
    {
        BasicAttackCombo = 0;
    }
    LastBasicAttackTime = Now;
    LastBasicAttackFrame = GFrameCounter;

    const int32 ComboLength = FMath::Max(2, ThirdHitComboLength);
    BasicAttackCombo = (BasicAttackCombo % ComboLength) + 1;

    const bool bIsFinisher = BasicAttackCombo == ComboLength;
    LastBasicAttackMultiplier = bIsFinisher ? ThirdHitDamageMultiplier : 1.0f;

    // 다음 평타가 강화타일 때 태그를 켜 둔다 (UI·이펙트 표시용).
    SetLooseTagActive(ASRelicTags::Buff_ThirdHit, BasicAttackCombo == ComboLength - 1);
    RelicLog(bIsFinisher
        ? FString::Printf(TEXT("[2 3타] 평타 %d/%d -> 강화타! 피해 x%.2f"), BasicAttackCombo, ComboLength, ThirdHitDamageMultiplier)
        : FString::Printf(TEXT("[2 3타] 평타 %d/%d"), BasicAttackCombo, ComboLength),
        bIsFinisher ? FColor::Red : FColor::Silver);
    return LastBasicAttackMultiplier;
}

// ─────────────────────────────────────────────────────────────
// [3] 회피 마나 회복
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::OnRelicEvent_Dodge()
{
    if (!HasServerAuthority() || !HasRelic(ASRelicIds::DodgeRestoreMana))
    {
        return;
    }

    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC)
    {
        return;
    }

    const float MaxMana = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute());
    const float Amount = MaxMana * DodgeManaRestorePercent + DodgeManaRestoreFlat;
    if (Amount > 0.0f)
    {
        const float ManaBefore = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
        // 서버 전용 즉발 수정. PostGameplayEffectExecute 에서 [0, MaxMana] 로 클램프된다.
        ASC->ApplyModToAttribute(UASPlayerAttributeSet::GetManaAttribute(), EGameplayModOp::Additive, Amount);
        const float ManaAfter = ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute());
        RelicLog(FString::Printf(TEXT("[3 회피] 마나 %.0f -> %.0f (+%.0f, 최대 %.0f)"), ManaBefore, ManaAfter, ManaAfter - ManaBefore, MaxMana), FColor::Blue);
    }

    // 연출/BP 반응용 이벤트 (GA 의 Trigger 나 BP 의 Wait Gameplay Event 로 받을 수 있다)
    FGameplayEventData Payload;
    Payload.EventTag = ASRelicTags::Event_Dodge;
    Payload.Instigator = GetRelicPawn();
    Payload.EventMagnitude = Amount;
    ASC->HandleGameplayEvent(ASRelicTags::Event_Dodge, &Payload);
}

// ─────────────────────────────────────────────────────────────
// [5][6][10] 적 처치
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::OnRelicEvent_EnemyKilled()
{
    if (!HasServerAuthority())
    {
        return;
    }

    const UWorld* World = GetWorld();
    const double Now = World ? World->GetTimeSeconds() : 0.0;

    // [5] 슬라이딩 윈도우: 최근 Window 초 안의 처치 수
    if (HasRelic(ASRelicIds::MultiKillBuff))
    {
        RecentKillTimes.Add(Now);
        RecentKillTimes.RemoveAll([Now, this](const double Time) { return Now - Time > MultiKillWindow; });
        if (GetDebugLevel() >= 2)
        {
            RelicLog(FString::Printf(TEXT("[5 멀티킬] %.0f초 내 처치 %d/%d"), MultiKillWindow, RecentKillTimes.Num(), MultiKillRequiredKills), FColor::Silver);
        }
        if (RecentKillTimes.Num() >= MultiKillRequiredKills)
        {
            RecentKillTimes.Reset();
            MultiKillBuffRemaining = MultiKillBuffDuration; // 이미 켜져 있으면 갱신
            SetLooseTagActive(ASRelicTags::Buff_MultiKill, true);
            RelicLog(FString::Printf(TEXT("[5 멀티킬] 버프 발동! %.1f초 동안 피해 x%.2f"), MultiKillBuffDuration, MultiKillDamageMultiplier), FColor::Red);
        }
    }

    // [6] 미처치 시간 초기화
    if (HasRelic(ASRelicIds::NoKillBonusDamage))
    {
        if (TimeWithoutKill > NoKillStartDelay)
        {
            const float Bonus = FMath::Min(NoKillMaxBonus, (TimeWithoutKill - NoKillStartDelay) * NoKillDamagePerSecond);
            RelicLog(FString::Printf(TEXT("[6 미처치] 처치 -> %.1f초 누적 보너스 +%.0f%% 초기화"), TimeWithoutKill, Bonus * 100.0f), FColor::Orange);
        }
        TimeWithoutKill = 0.0f;
        SetLooseTagActive(ASRelicTags::Buff_NoKill, false);
    }

    // [10] 랜덤 능력치: 꺼져 있으면 굴리고, 켜져 있으면 지속시간만 갱신
    if (HasRelic(ASRelicIds::RandomStatOnKill))
    {
        if (ActiveRandomStat == EASRelicRandomStat::None)
        {
            const EASRelicRandomStat Rolled = static_cast<EASRelicRandomStat>(
                FMath::RandRange(static_cast<int32>(EASRelicRandomStat::Damage), static_cast<int32>(EASRelicRandomStat::DamageReduction)));
            StartRandomStat(Rolled);
        }
        else
        {
            RandomStatRemaining = RandomStatDuration;
            if (GetDebugLevel() >= 2)
            {
                RelicLog(FString::Printf(TEXT("[10 랜덤] 처치 -> 지속시간 %.1f초로 갱신"), RandomStatDuration), FColor::Silver);
            }
        }
    }
}

void UASRelicComponent::StartRandomStat(const EASRelicRandomStat Stat)
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC || Stat == EASRelicRandomStat::None)
    {
        return;
    }

    EndRandomStat();
    ActiveRandomStat = Stat;
    RandomStatRemaining = RandomStatDuration;

    // 기본값에 더했다가 EndRandomStat 에서 같은 양을 빼서 되돌린다 (GE 에셋 없이 동작).
    if (Stat == EASRelicRandomStat::MoveSpeed && ASC->HasAttributeSetForAttribute(UASCombatAttributeSet::GetMoveSpeedAttribute()))
    {
        AppliedMoveSpeedBonus = RandomStatMoveSpeedBonus;
        ASC->ApplyModToAttribute(UASCombatAttributeSet::GetMoveSpeedAttribute(), EGameplayModOp::Additive, AppliedMoveSpeedBonus);
    }
    else if (Stat == EASRelicRandomStat::DamageReduction && ASC->HasAttributeSetForAttribute(UASHealthAttributeSet::GetDamageReductionAttribute()))
    {
        AppliedDamageReductionBonus = RandomStatDamageReductionBonus;
        ASC->ApplyModToAttribute(UASHealthAttributeSet::GetDamageReductionAttribute(), EGameplayModOp::Additive, AppliedDamageReductionBonus);
    }
    // Damage 는 GetOutgoingStateMultiplier 에서 처리한다.

    SetLooseTagActive(ASRelicTags::Buff_RandomStat, true);
    if (Stat == EASRelicRandomStat::Damage)
    {
        RelicLog(FString::Printf(TEXT("[10 랜덤] 피해 x%.2f (%.1f초)"), RandomStatDamageMultiplier, RandomStatDuration), FColor::Magenta);
    }
    else if (Stat == EASRelicRandomStat::MoveSpeed)
    {
        RelicLog(FString::Printf(TEXT("[10 랜덤] 이동 속도 +%.0f -> MoveSpeed 현재 %.0f (%.1f초)"), AppliedMoveSpeedBonus,
            ASC->GetNumericAttribute(UASCombatAttributeSet::GetMoveSpeedAttribute()), RandomStatDuration), FColor::Magenta);
    }
    else
    {
        RelicLog(FString::Printf(TEXT("[10 랜덤] 받는 피해 감소 +%.0f%% -> DamageReduction 현재 %.2f (%.1f초)"), AppliedDamageReductionBonus * 100.0f,
            ASC->GetNumericAttribute(UASHealthAttributeSet::GetDamageReductionAttribute()), RandomStatDuration), FColor::Magenta);
    }
}

void UASRelicComponent::EndRandomStat()
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (ActiveRandomStat != EASRelicRandomStat::None)
    {
        RelicLog(TEXT("[10 랜덤] 버프 종료 (능력치 원상복구)"), FColor::Magenta);
    }
    if (ASC)
    {
        if (AppliedMoveSpeedBonus != 0.0f)
        {
            ASC->ApplyModToAttribute(UASCombatAttributeSet::GetMoveSpeedAttribute(), EGameplayModOp::Additive, -AppliedMoveSpeedBonus);
        }
        if (AppliedDamageReductionBonus != 0.0f)
        {
            ASC->ApplyModToAttribute(UASHealthAttributeSet::GetDamageReductionAttribute(), EGameplayModOp::Additive, -AppliedDamageReductionBonus);
        }
    }
    AppliedMoveSpeedBonus = 0.0f;
    AppliedDamageReductionBonus = 0.0f;
    ActiveRandomStat = EASRelicRandomStat::None;
    RandomStatRemaining = 0.0f;
    SetLooseTagActive(ASRelicTags::Buff_RandomStat, false);
}

// ─────────────────────────────────────────────────────────────
// [7] 피격 광역 반사
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::OnRelicEvent_TakeDamage(const float DamageTaken)
{
    // 체력 변경 델리게이트는 클라이언트에서도 불리므로 서버에서만 처리한다.
    if (!HasServerAuthority() || ReflectCooldownRemaining > 0.0f || !HasRelic(ASRelicIds::TakeDamageAoE))
    {
        return;
    }

    ReflectCooldownRemaining = ReflectCooldown;
    SetLooseTagActive(ASRelicTags::Cooldown_TakeDamage, true);
    RelicLog(FString::Printf(TEXT("[7 반사] 피격 %.0f -> 반사 발동 (쿨타임 %.0f초)"), DamageTaken, ReflectCooldown), FColor::Red);

    // 피격은 Mass 몬스터 처리 도중에 들어올 수 있다. Mass 엔티티를 즉시 수정하면 거부되므로 다음 틱으로 미룬다.
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, DamageTaken]()
        {
            ExecuteReflectAoE(DamageTaken);
        }));
    }
}

void UASRelicComponent::ExecuteReflectAoE(const float DamageTaken)
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    APawn* Pawn = GetRelicPawn();
    UWorld* World = GetWorld();
    if (!ASC || !IsValid(Pawn) || !World || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
    {
        return;
    }

    UASCombatTargetSubsystem* CombatTargets = World->GetSubsystem<UASCombatTargetSubsystem>();
    if (!CombatTargets)
    {
        return;
    }

    const float ReflectDamage = ReflectFlatDamage + FMath::Max(0.0f, DamageTaken) * ReflectDamageTakenRatio;
    if (ReflectDamage <= 0.0f)
    {
        return;
    }

    UClass* EffectClass = ReflectDamageEffectClass ? ReflectDamageEffectClass.Get() : UASItemDamageEffect::StaticClass();
    // MakeEffectContext 가 Instigator=PlayerState, EffectCauser=아바타 로 채운다.
    const FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
    FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(EffectClass, 1.0f, Context);
    if (!Spec.IsValid())
    {
        return;
    }
    Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -ReflectDamage);

    const TArray<FGameplayEffectSpecHandle> Specs{ Spec };
    FASCombatTargetQuery Query;
    Query.SearchOrigin = Pawn->GetActorLocation();
    Query.SearchRadius = ReflectRadius;
    Query.Instigator = Pawn;
    Query.bCanHitPlayers = false;
    const FASCombatApplyResult Result = CombatTargets->ResolveAndApply(Query, Specs);
    RelicLog(FString::Printf(TEXT("[7 반사] 반경 %.0fcm, 피해 %.0f -> Actor %d명 + Mass %d마리 적중"),
        ReflectRadius, ReflectDamage, Result.ActorTargets.Num(), Result.NonActorHitCount), FColor::Red);

    if (ReflectGameplayCue.IsValid())
    {
        FGameplayCueParameters CueParams;
        CueParams.Location = Pawn->GetActorLocation();
        CueParams.RawMagnitude = ReflectRadius;
        CueParams.Instigator = Pawn;
        ASC->ExecuteGameplayCue(ReflectGameplayCue, CueParams);
    }
}

// ─────────────────────────────────────────────────────────────
// 피해 배율
// ─────────────────────────────────────────────────────────────

float UASRelicComponent::GetOutgoingStateMultiplier(const bool bIsSkillDamage, FString* OutBreakdown) const
{
    auto Note = [OutBreakdown](const TCHAR* Label, const float Value)
    {
        if (OutBreakdown)
        {
            OutBreakdown->Appendf(TEXT("%s%s x%.2f"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), Label, Value);
        }
    };

    if (EquippedRelics.IsEmpty())
    {
        return 1.0f;
    }

    float Multiplier = 1.0f;
    const UASAbilitySystemComponent* ASC = GetRelicASC();

    // [1] 마나 30% 이하 + 스킬 피해
    if (bIsSkillDamage && ASC && HasRelic(ASRelicIds::LowManaSkillDamage) && ASC->HasMatchingGameplayTag(ASRelicTags::LowMana))
    {
        Multiplier *= LowManaSkillDamageMultiplier;
        Note(TEXT("1저마나"), LowManaSkillDamageMultiplier);
    }

    // [4] 이동 스택
    if (MoveStack > 0 && HasRelic(ASRelicIds::ContinuousMoveDamage))
    {
        Multiplier *= 1.0f + MoveStack * MovingDamagePerStack;
        Note(TEXT("4이동"), 1.0f + MoveStack * MovingDamagePerStack);
    }

    // [5] 멀티킬 버프
    if (MultiKillBuffRemaining > 0.0f && HasRelic(ASRelicIds::MultiKillBuff))
    {
        Multiplier *= MultiKillDamageMultiplier;
        Note(TEXT("5멀티킬"), MultiKillDamageMultiplier);
    }

    // [6] 미처치 시간 비례
    if (HasRelic(ASRelicIds::NoKillBonusDamage) && TimeWithoutKill > NoKillStartDelay)
    {
        const float Bonus = FMath::Min(NoKillMaxBonus, (TimeWithoutKill - NoKillStartDelay) * NoKillDamagePerSecond);
        Multiplier *= 1.0f + Bonus;
        Note(TEXT("6미처치"), 1.0f + Bonus);
    }

    // [10] 랜덤 능력치 - 피해
    if (ActiveRandomStat == EASRelicRandomStat::Damage)
    {
        Multiplier *= RandomStatDamageMultiplier;
        Note(TEXT("10랜덤"), RandomStatDamageMultiplier);
    }

    return Multiplier;
}

float UASRelicComponent::GetDistanceDamageMultiplier(const FVector& TargetLocation, FString* OutBreakdown) const
{
    const bool bFar = HasRelic(ASRelicIds::FarDistanceDamage);
    const bool bClose = HasRelic(ASRelicIds::CloseDistanceDamage);
    if (!bFar && !bClose)
    {
        return 1.0f;
    }

    const APawn* Pawn = GetRelicPawn();
    if (!Pawn)
    {
        return 1.0f;
    }

    const float Distance = FVector::Dist2D(Pawn->GetActorLocation(), TargetLocation);
    float Multiplier = 1.0f;
    if (bFar && Distance >= FarDistanceThreshold)
    {
        Multiplier *= FarDistanceDamageMultiplier;   // [8]
        if (OutBreakdown) OutBreakdown->Appendf(TEXT("%s8원거리(%.0fcm) x%.2f"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), Distance, FarDistanceDamageMultiplier);
    }
    if (bClose && Distance <= CloseDistanceThreshold)
    {
        Multiplier *= CloseDistanceDamageMultiplier; // [9]
        if (OutBreakdown) OutBreakdown->Appendf(TEXT("%s9근거리(%.0fcm) x%.2f"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), Distance, CloseDistanceDamageMultiplier);
    }
    return Multiplier;
}

float UASRelicComponent::ModifyOutgoingDamage(const float Damage, const FGameplayEffectSpec& Spec, const AActor* Target) const
{
    if (Damage <= 0.0f || EquippedRelics.IsEmpty())
    {
        return Damage;
    }

    const int32 DebugLevel = GetDebugLevel();
    FString Breakdown;
    FString* BreakdownPtr = DebugLevel > 0 ? &Breakdown : nullptr;
    const bool bSkill = IsSkillDamageSpec(Spec);

    float Multiplier = GetOutgoingStateMultiplier(bSkill, BreakdownPtr);
    float Distance = -1.0f;
    if (IsValid(Target))
    {
        Multiplier *= GetDistanceDamageMultiplier(Target->GetActorLocation(), BreakdownPtr);
        if (const APawn* Pawn = GetRelicPawn())
        {
            Distance = FVector::Dist2D(Pawn->GetActorLocation(), Target->GetActorLocation());
        }
    }
    const float Final = Damage * Multiplier;

    if (DebugLevel >= 2 || (DebugLevel >= 1 && !FMath::IsNearlyEqual(Multiplier, 1.0f)))
    {
        RelicLog(FString::Printf(TEXT("[피해] %s -> %s (%.0fcm): %.1f -> %.1f (x%.2f) [%s]"),
            bSkill ? TEXT("스킬") : TEXT("일반"), *GetNameSafe(Target), Distance, Damage, Final, Multiplier,
            Breakdown.IsEmpty() ? TEXT("보정 없음") : *Breakdown), FColor::Yellow);
    }
    return Final;
}

// ─────────────────────────────────────────────────────────────
// 디버그
// ─────────────────────────────────────────────────────────────

FString UASRelicComponent::GetDebugStatusString() const
{
    TArray<FString> Ids;
    for (const TObjectPtr<UASRelicDefinition>& Definition : EquippedRelics)
    {
        Ids.Add(Definition ? Definition->RelicId.ToString() : TEXT("(null)"));
    }

    const UASAbilitySystemComponent* ASC = GetRelicASC();
    const float Mana = ASC ? ASC->GetNumericAttribute(UASPlayerAttributeSet::GetManaAttribute()) : 0.0f;
    const float MaxMana = ASC ? ASC->GetNumericAttribute(UASPlayerAttributeSet::GetMaxManaAttribute()) : 0.0f;

    static const TCHAR* RandomStatNames[] = { TEXT("None"), TEXT("Damage"), TEXT("MoveSpeed"), TEXT("DamageReduction") };
    const int32 RandomIndex = FMath::Clamp(static_cast<int32>(ActiveRandomStat), 0, 3);

    return FString::Printf(
        TEXT("장착(%d/%d%s): %s | 배율 평타 x%.2f 스킬 x%.2f | 마나 %.0f/%.0f LowMana=%d | 콤보 %d | 이동스택 %d | 최근킬 %d 멀티킬 %.1fs | 미처치 %.1fs | 반사CD %.1fs | 랜덤 %s %.1fs"),
        EquippedRelics.Num(), SlotCount, bDebugIgnoreSlotLimit ? TEXT(" 제한무시") : TEXT(""),
        Ids.IsEmpty() ? TEXT("-") : *FString::Join(Ids, TEXT(", ")),
        GetOutgoingStateMultiplier(false), GetOutgoingStateMultiplier(true),
        Mana, MaxMana, ASC ? ASC->GetTagCount(ASRelicTags::LowMana) : 0,
        BasicAttackCombo, MoveStack, RecentKillTimes.Num(), MultiKillBuffRemaining,
        TimeWithoutKill, ReflectCooldownRemaining, RandomStatNames[RandomIndex], RandomStatRemaining);
}
