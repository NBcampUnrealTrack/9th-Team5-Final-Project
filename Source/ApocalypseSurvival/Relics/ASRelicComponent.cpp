#include "Relics/ASRelicComponent.h"

#include "AbilitySystemComponent.h"
#include "Core/Framework/ASPlayerState.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameplayEffect.h"
#include "GAS/ASAbilitySystemComponent.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"
#include "Relics/ASRelicTags.h"
#include "Relics/GAS/ASRelicAbilities.h"
#include "Relics/GAS/ASRelicAttributeSet.h"
#include "Skills/ASSkillAbility.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogASRelic, Log, All);

static TAutoConsoleVariable<int32> CVarRelicDebug(
    TEXT("as.Relic.Debug"),
    1,
    TEXT("유물 디버그 로그. 0=끔, 1=유물 이벤트와 유물로 보정된 피해만, 2=보정 없는 피해와 Mass 개별 대상까지 모두"),
    ECVF_Cheat);

UASRelicComponent::UASRelicComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    SetIsReplicatedByDefault(true);
}

void UASRelicComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UASRelicComponent, EquippedRelics, COND_OwnerOnly);
    DOREPLIFETIME_CONDITION(UASRelicComponent, SlotCount, COND_OwnerOnly);
    DOREPLIFETIME_CONDITION(UASRelicComponent, EquippedRelicItemIds, COND_OwnerOnly);
}

void UASRelicComponent::BeginPlay()
{
    Super::BeginPlay();
    if (HasServerAuthority())
    {
        EnsureRelicAttributeSet();
    }
}

// ─────────────────────────────────────────────────────────────
// 조회
// ─────────────────────────────────────────────────────────────

UASRelicComponent* UASRelicComponent::FindRelicComponent(const AActor* Actor)
{
    const AActor* Current = Actor;
    for (int32 Depth = 0; Current && Depth < 4; ++Depth)
    {
        if (const AASPlayerState* PS = Cast<AASPlayerState>(Current))
        {
            return PS->GetRelicComponent();
        }
        if (const APawn* Pawn = Cast<APawn>(Current))
        {
            const AASPlayerState* PS = Pawn->GetPlayerState<AASPlayerState>();
            return PS ? PS->GetRelicComponent() : nullptr;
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

TSubclassOf<UASRelicPassiveAbility> UASRelicComponent::GetDefaultAbilityClass(const FName RelicId)
{
    if (RelicId == ASRelicIds::LowManaSkillDamage)   return UASRelicAbility_LowManaSkillDamage::StaticClass();
    if (RelicId == ASRelicIds::ThirdHitBonus)        return UASRelicAbility_ThirdHitBonus::StaticClass();
    if (RelicId == ASRelicIds::DodgeRestoreMana)     return UASRelicAbility_DodgeRestoreMana::StaticClass();
    if (RelicId == ASRelicIds::ContinuousMoveDamage) return UASRelicAbility_ContinuousMoveDamage::StaticClass();
    if (RelicId == ASRelicIds::MultiKillBuff)        return UASRelicAbility_MultiKillBuff::StaticClass();
    if (RelicId == ASRelicIds::NoKillBonusDamage)    return UASRelicAbility_NoKillBonusDamage::StaticClass();
    if (RelicId == ASRelicIds::TakeDamageAoE)        return UASRelicAbility_TakeDamageAoE::StaticClass();
    if (RelicId == ASRelicIds::FarDistanceDamage)    return UASRelicAbility_FarDistanceDamage::StaticClass();
    if (RelicId == ASRelicIds::CloseDistanceDamage)  return UASRelicAbility_CloseDistanceDamage::StaticClass();
    if (RelicId == ASRelicIds::RandomStatOnKill)     return UASRelicAbility_RandomStatOnKill::StaticClass();
    return nullptr;
}

UASAbilitySystemComponent* UASRelicComponent::GetRelicASC() const
{
    const AASPlayerState* PlayerState = Cast<AASPlayerState>(GetOwner());
    return PlayerState ? PlayerState->GetASAbilitySystemComponent() : nullptr;
}

APawn* UASRelicComponent::GetRelicPawn() const
{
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

void UASRelicComponent::EnsureRelicAttributeSet() const
{
    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (ASC && !ASC->GetSet<UASRelicAttributeSet>())
    {
        // PlayerState 생성자를 건드리지 않고 런타임에 추가한다. ASC 가 소유자에게 복제한다.
        ASC->AddAttributeSetSubobject(NewObject<UASRelicAttributeSet>(GetOwner(), TEXT("RelicAttributeSet")));
    }
}

// ─────────────────────────────────────────────────────────────
// 장착 / 해제
// ─────────────────────────────────────────────────────────────

bool UASRelicComponent::EquipRelic(UASRelicDefinition* Definition, FString& OutError)
{
    return EquipRelicInternal(Definition, FGuid(), OutError);
}

bool UASRelicComponent::EquipRelicInternal(UASRelicDefinition* Definition, const FGuid& SourceItemId, FString& OutError)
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

    TSubclassOf<UASRelicPassiveAbility> AbilityClass = Definition->RelicAbility;
    const bool bUsingDefaultAbility = !AbilityClass;
    if (!AbilityClass)
    {
        AbilityClass = GetDefaultAbilityClass(Definition->RelicId);
    }
    const UASAbilitySet* AbilitySet = Definition->AbilitySet;
    const bool bHasAbilitySet = AbilitySet
        && (!AbilitySet->GetGrantedAbilities().IsEmpty() || !AbilitySet->GetGrantedEffects().IsEmpty());
    if (!AbilityClass && !bHasAbilitySet)
    {
        OutError = FString::Printf(TEXT("Relic %s has no RelicAbility, no default ability for its RelicId, and no AbilitySet."),
            *Definition->RelicId.ToString());
        return false;
    }

    EnsureRelicAttributeSet();

    FASAppliedRelic& Applied = AppliedRelics.AddDefaulted_GetRef();
    Applied.Definition = Definition;
    Applied.SourceItemId = SourceItemId;
    if (bHasAbilitySet)
    {
        AbilitySet->GiveToAbilitySystem(ASC, &Applied.GrantedHandles, Definition);
    }
    if (AbilityClass)
    {
        // SourceObject = 유물 DA. GA 에서 GetCurrentSourceObject() 로 DA 를 읽을 수 있다.
        FGameplayAbilitySpec Spec(AbilityClass, 1, INDEX_NONE, Definition);
        Applied.RelicAbilityHandle = ASC->GiveAbility(Spec); // OnGiveAbility 에서 자동 활성화
        Applied.GrantedHandles.AddAbilitySpecHandle(Applied.RelicAbilityHandle);
    }
    if (Applied.GrantedHandles.IsEmpty())
    {
        OutError = FString::Printf(TEXT("Relic %s did not grant any GAS entries."), *Definition->RelicId.ToString());
        AppliedRelics.Pop();
        return false;
    }

    EquippedRelics.Add(Definition);
    if (SourceItemId.IsValid())
    {
        EquippedRelicItemIds.AddUnique(SourceItemId);
    }
    RelicLog(FString::Printf(TEXT("장착: %s (%d/%d) GA=%s%s"), *Definition->RelicId.ToString(), EquippedRelics.Num(), SlotCount,
        *GetNameSafe(AbilityClass.Get()), bUsingDefaultAbility ? TEXT(" (DA 의 RelicAbility 비어 있음 - 기본 GA 사용)") : TEXT("")),
        FColor::White);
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
    RelicLog(FString::Printf(TEXT("해제: %s (GA 회수)"), *RelicId.ToString()), FColor::White);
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
            // GA 를 회수하면 EndAbility 에서 GA 가 건 GE·태그·타이머가 함께 정리된다.
            Applied.GrantedHandles.TakeFromAbilitySystem(ASC);
        }
        if (Applied.SourceItemId.IsValid())
        {
            EquippedRelicItemIds.Remove(Applied.SourceItemId);
        }
        AppliedRelics.RemoveAt(Index);
        return;
    }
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
    AppliedRelics.Reset();
    EquippedRelics.Reset();
    EquippedRelicItemIds.Reset();
    SlotCount = DefaultSlotCount;
    bDebugIgnoreSlotLimit = false;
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

// ─────────────────────────────────────────────────────────────
// 인벤토리 유물 아이템
// ─────────────────────────────────────────────────────────────

bool UASRelicComponent::ToggleRelicItem(UASInventoryComponent* Inventory, UASItemInstance* Item, FText& OutError)
{
    OutError = FText::GetEmpty();
    const UASItemDefinition* ItemDefinition = IsValid(Item) ? Item->GetItemDefinition() : nullptr;
    if (!IsValid(Inventory) || !Inventory->GetOwner() || !Inventory->GetOwner()->HasAuthority()
        || !ItemDefinition || ItemDefinition->ItemType != EASItemType::Relic)
    {
        return false;
    }
    UASRelicDefinition* RelicDefinition = ItemDefinition->RelicDefinition;
    if (!IsValid(RelicDefinition) || RelicDefinition->RelicId.IsNone())
    {
        OutError = NSLOCTEXT("ASRelic", "NoRelicData", "유물 정보가 설정되지 않은 아이템입니다.");
        return false;
    }

    // 인벤토리는 PlayerController 에 있다. Controller → PlayerState 로 유물 컴포넌트를 찾는다.
    UASRelicComponent* Relics = FindRelicComponent(Inventory->GetOwner());
    if (!Relics)
    {
        OutError = NSLOCTEXT("ASRelic", "NoRelicComponent", "유물을 장착할 수 없는 상태입니다.");
        return false;
    }

    const FGuid ItemId = Item->GetInstanceId();
    if (Relics->IsRelicItemEquipped(ItemId))
    {
        return Relics->UnequipRelic(RelicDefinition->RelicId);
    }
    if (Relics->HasRelic(RelicDefinition->RelicId))
    {
        OutError = NSLOCTEXT("ASRelic", "AlreadyEquipped", "같은 유물을 이미 장착 중입니다.");
        return false;
    }

    FString Error;
    if (!Relics->EquipRelicInternal(RelicDefinition, ItemId, Error))
    {
        OutError = Error.Contains(TEXT("no free relic slots"))
            ? FText::Format(NSLOCTEXT("ASRelic", "SlotsFull", "유물 슬롯이 가득 찼습니다. ({0}/{0}) 장착 중인 유물을 먼저 해제하세요."),
                FText::AsNumber(Relics->GetSlotCount()))
            : FText::FromString(Error);
        return false;
    }
    Relics->BindSourceInventory(Inventory);
    return true;
}

void UASRelicComponent::BindSourceInventory(UASInventoryComponent* Inventory)
{
    if (SourceInventory.Get() == Inventory)
    {
        return;
    }
    if (UASInventoryComponent* Old = SourceInventory.Get())
    {
        Old->OnInventoryChanged.RemoveDynamic(this, &UASRelicComponent::HandleSourceInventoryChanged);
    }
    SourceInventory = Inventory;
    if (Inventory)
    {
        Inventory->OnInventoryChanged.AddUniqueDynamic(this, &UASRelicComponent::HandleSourceInventoryChanged);
    }
}

void UASRelicComponent::HandleSourceInventoryChanged()
{
    const UASInventoryComponent* Inventory = SourceInventory.Get();
    if (!Inventory || !HasServerAuthority())
    {
        return;
    }
    TArray<FName> ToUnequip;
    for (const FASAppliedRelic& Applied : AppliedRelics)
    {
        if (Applied.SourceItemId.IsValid() && Applied.Definition && !Inventory->FindItemById(Applied.SourceItemId))
        {
            ToUnequip.Add(Applied.Definition->RelicId);
        }
    }
    for (const FName& RelicId : ToUnequip)
    {
        RelicLog(FString::Printf(TEXT("유물 아이템이 인벤토리에서 빠짐 -> %s 자동 해제"), *RelicId.ToString()), FColor::Orange);
        UnequipRelic(RelicId);
    }
}

void UASRelicComponent::OnRep_EquippedRelics()
{
    OnRelicLoadoutChanged.Broadcast();
}

// ─────────────────────────────────────────────────────────────
// 이벤트 → GameplayEvent
// ─────────────────────────────────────────────────────────────

void UASRelicComponent::SendRelicEvent(const FGameplayTag& EventTag, const float Magnitude) const
{
    if (!HasServerAuthority())
    {
        return;
    }
    if (UASAbilitySystemComponent* ASC = GetRelicASC())
    {
        FGameplayEventData Payload;
        Payload.EventTag = EventTag;
        Payload.Instigator = GetRelicPawn();
        Payload.Target = GetRelicPawn();
        Payload.EventMagnitude = Magnitude;
        ASC->HandleGameplayEvent(EventTag, &Payload);
    }
}

void UASRelicComponent::OnRelicEvent_Dodge()
{
    SendRelicEvent(ASRelicTags::Event_Dodge, 0.0f);
}

void UASRelicComponent::OnRelicEvent_TakeDamage(const float DamageTaken)
{
    SendRelicEvent(ASRelicTags::Event_TakeDamage, DamageTaken);
}

float UASRelicComponent::ConsumeBasicAttackMultiplier()
{
    if (!HasServerAuthority())
    {
        return 1.0f;
    }
    UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC)
    {
        return 1.0f;
    }
    // 2번 GA 가 이 이벤트를 받아 콤보를 세고, 강화타면 Relic.Buff.ThirdHit 를 켠다(동기 처리).
    SendRelicEvent(ASRelicTags::Event_BasicAttack, 1.0f);
    if (ASC->HasMatchingGameplayTag(ASRelicTags::Buff_ThirdHit))
    {
        return 1.0f + ASC->GetNumericAttribute(UASRelicAttributeSet::GetFinisherDamageBonusAttribute());
    }
    return 1.0f;
}

// ─────────────────────────────────────────────────────────────
// 피해 배율
// ─────────────────────────────────────────────────────────────

bool UASRelicComponent::IsSkillDamageSpec(const FGameplayEffectSpec& Spec)
{
    const UGameplayAbility* Ability = Spec.GetEffectContext().GetAbility();
    return Ability && Ability->IsA<UASSkillAbility>();
}

float UASRelicComponent::GetOutgoingStateMultiplier(const bool bIsSkillDamage, FString* OutBreakdown) const
{
    const UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC || !ASC->GetSet<UASRelicAttributeSet>())
    {
        return 1.0f;
    }

    const float DamageBonus = ASC->GetNumericAttribute(UASRelicAttributeSet::GetDamageBonusAttribute());
    const float SkillBonus = bIsSkillDamage ? ASC->GetNumericAttribute(UASRelicAttributeSet::GetSkillDamageBonusAttribute()) : 0.0f;

    if (OutBreakdown)
    {
        if (!FMath::IsNearlyZero(DamageBonus))
        {
            OutBreakdown->Appendf(TEXT("%sDamageBonus +%.0f%%"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), DamageBonus * 100.0f);
        }
        if (!FMath::IsNearlyZero(SkillBonus))
        {
            OutBreakdown->Appendf(TEXT("%sSkillDamageBonus +%.0f%%"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), SkillBonus * 100.0f);
        }
    }
    return FMath::Max(0.0f, 1.0f + DamageBonus + SkillBonus);
}

float UASRelicComponent::GetDistanceDamageMultiplier(const FVector& TargetLocation, FString* OutBreakdown) const
{
    const UASAbilitySystemComponent* ASC = GetRelicASC();
    const APawn* Pawn = GetRelicPawn();
    if (!ASC || !Pawn || !ASC->GetSet<UASRelicAttributeSet>())
    {
        return 1.0f;
    }

    const float FarBonus = ASC->GetNumericAttribute(UASRelicAttributeSet::GetFarDamageBonusAttribute());
    const float FarRange = ASC->GetNumericAttribute(UASRelicAttributeSet::GetFarDamageRangeAttribute());
    const float CloseBonus = ASC->GetNumericAttribute(UASRelicAttributeSet::GetCloseDamageBonusAttribute());
    const float CloseRange = ASC->GetNumericAttribute(UASRelicAttributeSet::GetCloseDamageRangeAttribute());
    if (FMath::IsNearlyZero(FarBonus) && FMath::IsNearlyZero(CloseBonus))
    {
        return 1.0f;
    }

    const float Distance = FVector::Dist2D(Pawn->GetActorLocation(), TargetLocation);
    float Bonus = 0.0f;
    if (!FMath::IsNearlyZero(FarBonus) && FarRange > 0.0f && Distance >= FarRange)
    {
        Bonus += FarBonus;
        if (OutBreakdown) OutBreakdown->Appendf(TEXT("%sFarDamageBonus(%.0fcm>=%.0f) +%.0f%%"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), Distance, FarRange, FarBonus * 100.0f);
    }
    if (!FMath::IsNearlyZero(CloseBonus) && CloseRange > 0.0f && Distance <= CloseRange)
    {
        Bonus += CloseBonus;
        if (OutBreakdown) OutBreakdown->Appendf(TEXT("%sCloseDamageBonus(%.0fcm<=%.0f) +%.0f%%"), OutBreakdown->IsEmpty() ? TEXT("") : TEXT(", "), Distance, CloseRange, CloseBonus * 100.0f);
    }
    return 1.0f + Bonus;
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

FString UASRelicComponent::GetDebugStatusString() const
{
    TArray<FString> Ids;
    for (const TObjectPtr<UASRelicDefinition>& Definition : EquippedRelics)
    {
        Ids.Add(Definition ? Definition->RelicId.ToString() : TEXT("(null)"));
    }

    const UASAbilitySystemComponent* ASC = GetRelicASC();
    if (!ASC)
    {
        return TEXT("ASC 없음");
    }

    // 활성 유물 GA 상태
    TArray<FString> AbilityStates;
    for (const FASAppliedRelic& Applied : AppliedRelics)
    {
        const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Applied.RelicAbilityHandle);
        if (!Spec)
        {
            continue;
        }
        FString State = Spec->IsActive() ? TEXT("활성") : TEXT("비활성!");
        for (const UGameplayAbility* Instance : Spec->GetAbilityInstances())
        {
            if (const UASRelicPassiveAbility* Relic = Cast<UASRelicPassiveAbility>(Instance))
            {
                const FString Extra = Relic->GetRelicDebugString();
                if (!Extra.IsEmpty()) State += TEXT(" ") + Extra;
            }
        }
        AbilityStates.Add(State);
    }

    auto Attr = [ASC](const FGameplayAttribute& A) { return ASC->GetNumericAttribute(A); };
    return FString::Printf(
        TEXT("장착(%d/%d%s): %s | GA: %s | 어트리뷰트 Damage+%.0f%% Skill+%.0f%% Finisher+%.0f%% Far+%.0f%%(%.0fcm) Close+%.0f%%(%.0fcm) | 배율 일반 x%.2f 스킬 x%.2f"),
        EquippedRelics.Num(), SlotCount, bDebugIgnoreSlotLimit ? TEXT(" 제한무시") : TEXT(""),
        Ids.IsEmpty() ? TEXT("-") : *FString::Join(Ids, TEXT(", ")),
        AbilityStates.IsEmpty() ? TEXT("-") : *FString::Join(AbilityStates, TEXT(" / ")),
        Attr(UASRelicAttributeSet::GetDamageBonusAttribute()) * 100.0f,
        Attr(UASRelicAttributeSet::GetSkillDamageBonusAttribute()) * 100.0f,
        Attr(UASRelicAttributeSet::GetFinisherDamageBonusAttribute()) * 100.0f,
        Attr(UASRelicAttributeSet::GetFarDamageBonusAttribute()) * 100.0f, Attr(UASRelicAttributeSet::GetFarDamageRangeAttribute()),
        Attr(UASRelicAttributeSet::GetCloseDamageBonusAttribute()) * 100.0f, Attr(UASRelicAttributeSet::GetCloseDamageRangeAttribute()),
        GetOutgoingStateMultiplier(false), GetOutgoingStateMultiplier(true));
}
