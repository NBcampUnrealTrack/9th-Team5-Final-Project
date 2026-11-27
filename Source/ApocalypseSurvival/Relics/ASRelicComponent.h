#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectTypes.h"
#include "GAS/ASAbilitySet.h"
#include "Relics/Data/ASRelicDefinition.h"
#include "ASRelicComponent.generated.h"

class UASAbilitySystemComponent;
class UASRelicPassiveAbility;
class UASInventoryComponent;
class UASItemInstance;
struct FGameplayEffectSpec;

USTRUCT()
struct FASAppliedRelic
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UASRelicDefinition> Definition = nullptr;

    /** AbilitySet 으로 받은 것 + 유물 GA 핸들. TakeFromAbilitySystem 으로 한 번에 회수한다. */
    UPROPERTY()
    FASAbilitySet_GrantedHandles GrantedHandles;

    FGameplayAbilitySpecHandle RelicAbilityHandle;

    /** 인벤토리 유물 아이템으로 장착했으면 그 아이템 GUID. 상자 직접 획득·치트는 비어 있다. */
    FGuid SourceItemId;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASRelicLoadoutChanged);

/**
 * 유물 슬롯 관리자. PlayerState 에 붙는다.
 *
 * 유물 효과 자체는 GAS 로 동작한다.
 *   DA(UASRelicDefinition) --장착--> GA(UASRelicPassiveAbility 자식) 부여 --발동--> GE(ASRelicEffects) 적용
 *   GE 는 UASRelicAttributeSet 의 보너스 어트리뷰트를 올리고, 피해 계산이 그 값을 읽는다.
 *
 * 이 컴포넌트가 하는 일
 *  - 장착/해제/슬롯 수/복제
 *  - 외부 이벤트(회피·피격·평타)를 GameplayEvent 로 바꿔 ASC 에 전달
 *  - 피해 계산 코드가 쓰는 배율 조회(어트리뷰트 읽기)와 디버그 로그
 */
UCLASS(ClassGroup = (Relics), meta = (BlueprintSpawnableComponent))
class APOCALYPSESURVIVAL_API UASRelicComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static constexpr int32 DefaultSlotCount = 2;
    static constexpr int32 MaximumSlotCount = 3;

    UASRelicComponent();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void BeginPlay() override;

    /** Pawn / PlayerState / Controller / 투사체(Owner·Instigator 체인) 어느 것을 넣어도 유물 컴포넌트를 찾아 준다. */
    static UASRelicComponent* FindRelicComponent(const AActor* Actor);

    /** RelicId 에 대응하는 기본 C++ 유물 GA. DA 의 RelicAbility 가 비었을 때 쓴다. */
    static TSubclassOf<UASRelicPassiveAbility> GetDefaultAbilityClass(FName RelicId);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool EquipRelic(UASRelicDefinition* Definition, FString& OutError);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool UnequipRelic(FName RelicId);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    bool SetSlotCount(int32 NewSlotCount);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics")
    void ResetForNewMatch();

    UFUNCTION(BlueprintPure, Category = "Relics")
    TArray<UASRelicDefinition*> GetEquippedRelics() const;

    UFUNCTION(BlueprintPure, Category = "Relics")
    int32 GetSlotCount() const { return SlotCount; }

    UFUNCTION(BlueprintPure, Category = "Relics")
    bool HasRelic(FName RelicId) const;

    // --- 인벤토리 유물 아이템 (ItemType = Relic) ---

    /** 서버 전용. 유물 아이템 클릭: 장착 중이면 해제, 아니면 장착. 실패 시 OutError 에 사용자용 문구. */
    static bool ToggleRelicItem(UASInventoryComponent* Inventory, UASItemInstance* Item, FText& OutError);

    /** 이 아이템 인스턴스로 장착된 유물이 있는지 (클라이언트에서도 사용 가능, 인벤토리 E 표시용). */
    UFUNCTION(BlueprintPure, Category = "Relics")
    bool IsRelicItemEquipped(FGuid ItemInstanceId) const { return ItemInstanceId.IsValid() && EquippedRelicItemIds.Contains(ItemInstanceId); }

    UPROPERTY(BlueprintAssignable, Category = "Relics")
    FASRelicLoadoutChanged OnRelicLoadoutChanged;

    // --- 외부 이벤트 → GameplayEvent (서버에서만 전달) ---

    /** 회피 시작. Relic.Event.Dodge 를 ASC 로 보낸다. */
    UFUNCTION(BlueprintCallable, Category = "Relics|Events")
    void OnRelicEvent_Dodge();

    /** 피격. Relic.Event.TakeDamage (EventMagnitude = 받은 피해) 를 ASC 로 보낸다. */
    UFUNCTION(BlueprintCallable, Category = "Relics|Events")
    void OnRelicEvent_TakeDamage(float DamageTaken = 0.0f);

    /** 평타 1회. Relic.Event.BasicAttack 을 보내고, 이번 평타가 강화타면 (1 + FinisherDamageBonus) 를 돌려준다. */
    float ConsumeBasicAttackMultiplier();

    // --- 피해 배율 조회 (공격자 ASC 의 UASRelicAttributeSet 값을 읽는다) ---

    /** Actor 대상 피해: 상태 배율 × 거리 배율 */
    float ModifyOutgoingDamage(float Damage, const FGameplayEffectSpec& Spec, const AActor* Target) const;

    /** (1 + DamageBonus + [스킬] SkillDamageBonus) */
    float GetOutgoingStateMultiplier(bool bIsSkillDamage, FString* OutBreakdown = nullptr) const;

    /** (1 + [거리 조건 충족 시] Far/CloseDamageBonus) */
    float GetDistanceDamageMultiplier(const FVector& TargetLocation, FString* OutBreakdown = nullptr) const;

    static bool IsSkillDamageSpec(const FGameplayEffectSpec& Spec);

    // --- 디버그 ---

    /** 콘솔 변수 as.Relic.Debug (0=끔, 1=이벤트+보정된 피해, 2=모든 피해/Mass 개별 대상까지). */
    static int32 GetDebugLevel();
    void RelicLog(const FString& Message, const FColor& Color = FColor::Cyan) const;
    void SetDebugIgnoreSlotLimit(const bool bIgnore) { bDebugIgnoreSlotLimit = bIgnore; }
    FString GetDebugStatusString() const;

private:
    UASAbilitySystemComponent* GetRelicASC() const;
    APawn* GetRelicPawn() const;
    bool HasServerAuthority() const;
    void EnsureRelicAttributeSet() const;
    void RemoveAppliedRelic(FName RelicId);
    bool EquipRelicInternal(UASRelicDefinition* Definition, const FGuid& SourceItemId, FString& OutError);
    void BindSourceInventory(UASInventoryComponent* Inventory);

    /** 장착에 쓴 아이템이 인벤토리에서 빠지면(버림·상자로 옮김) 그 유물을 해제한다. */
    UFUNCTION()
    void HandleSourceInventoryChanged();
    void SendRelicEvent(const FGameplayTag& EventTag, float Magnitude) const;

    UFUNCTION()
    void OnRep_EquippedRelics();

    UPROPERTY(ReplicatedUsing = OnRep_EquippedRelics)
    TArray<TObjectPtr<UASRelicDefinition>> EquippedRelics;

    UPROPERTY(ReplicatedUsing = OnRep_EquippedRelics)
    int32 SlotCount = DefaultSlotCount;

    /** 아이템으로 장착된 유물의 아이템 GUID. 인벤토리 UI 의 장착 표시용으로 소유자에게 복제한다. */
    UPROPERTY(ReplicatedUsing = OnRep_EquippedRelics)
    TArray<FGuid> EquippedRelicItemIds;

    UPROPERTY(Transient)
    TArray<FASAppliedRelic> AppliedRelics;

    TWeakObjectPtr<UASInventoryComponent> SourceInventory;

    bool bDebugIgnoreSlotLimit = false;
};
