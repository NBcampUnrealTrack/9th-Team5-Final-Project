#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Items/Data/ASItemTypes.h"
#include "Core/Combat/ASCombatImpactTypes.h"
#include "ASItemDefinition.generated.h"

class AActor;
class UGameplayAbility;
class UGameplayEffect;
class UASWeaponAttackProfile;
class UStaticMesh;
class UTexture2D;
class UASRelicDefinition;
class FDataValidationContext;

/**
 * Static, designer-authored data shared by every instance of an item.
 * Quantity belongs to the inventory; equipped state belongs to the equipment component.
 */
UCLASS(BlueprintType, Const)
class APOCALYPSESURVIVAL_API UASItemDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Missing tags use DefaultValue. Explicit values are returned unchanged so callers can reject invalid parameters. */
	UFUNCTION(BlueprintPure, Category = "Item|Consumable|GAS")
	float GetEffectMagnitude(FGameplayTag Tag, float DefaultValue = 0.0f) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
	/** Stable identifier. Do not derive gameplay logic from the asset name or path. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	FName ItemId = NAME_None;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (MultiLine = true))
	FText Description;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	EASItemType ItemType = EASItemType::Weapon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Quest", meta = (Categories = "Quest.Target"))
	FGameplayTag QuestTargetTag;

	/** Authored per definition; independent of the chest that drops this item. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item")
	EASLootRarity Rarity = EASLootRarity::Uncommon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item", meta = (ClampMin = "1", UIMin = "1"))
	int32 MaxStackSize = 1;

	/** Additional storage granted only while this particular bag item is equipped. Quick slots stay at ten. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Bag",
		meta = (ClampMin = "0", ClampMax = "256", EditCondition = "ItemType == EASItemType::Bag", EditConditionHides))
	int32 BagAdditionalSlots = 8;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Visual")
	TSoftObjectPtr<UTexture2D> Icon;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Visual")
	TSoftObjectPtr<UStaticMesh> WorldMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Tags", meta = (Categories = "Item"))
	FGameplayTagContainer ItemTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon",
		meta = (EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	EASWeaponType WeaponType = EASWeaponType::None;

	/** Actor spawned and attached when this weapon is equipped. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon",
		meta = (EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	TSoftClassPtr<AActor> EquippedActorClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon",
		meta = (EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	FName EquippedSocketName = NAME_None;

	/** Defines melee/ranged cost, hit behavior, and attack animation for the character-owned attack GA. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon|Attack",
		meta = (EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	TSoftObjectPtr<UASWeaponAttackProfile> AttackProfile;
	
	/** 무기 또는 특수탄의 공격 속성. 약점 피해와 상태이상을 결정한다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon|Attack",
		meta = (EditCondition = "ItemType == EASItemType::Weapon || ItemType == EASItemType::Ammo", EditConditionHides))
	EASElement Element = EASElement::None;

	/** 0이면 탄착에 범위 피해를 적용하지 않는다. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Ammo",
		meta = (ClampMin = "0.0", Units = "cm", EditCondition = "ItemType == EASItemType::Ammo", EditConditionHides))
	float AmmoSplashRadius = 0.0f;

	/** 직격 피해에 곱해 주변 적에게 적용하는 피해 계수. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Ammo",
		meta = (ClampMin = "0.0", EditCondition = "ItemType == EASItemType::Ammo", EditConditionHides))
	float AmmoSplashDamageMultiplier = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Ammo",
		meta = (EditCondition = "ItemType == EASItemType::Ammo", EditConditionHides))
	FASAmmoMonsterControl AmmoControl;

	/** Whether this round applies its element's default status effect. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Ammo",
		meta = (EditCondition = "ItemType == EASItemType::Ammo", EditConditionHides))
	bool bAmmoAppliesElementStatus = true;

	/** Must derive from ASItemUseAbility; CommitAbility consumes UseQuantity. Null uses the default data-driven ability. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Consumable|GAS",
		meta = (EditCondition = "ItemType == EASItemType::Consumable", EditConditionHides))
	TSoftClassPtr<UGameplayAbility> UseAbility;

	/** Units consumed by one successful CommitAbility. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Consumable|GAS",
		meta = (ClampMin = "1", EditCondition = "ItemType == EASItemType::Consumable", EditConditionHides))
	int32 UseQuantity = 1;

	/** Self effects used by the default consumable ability. May be empty for a custom UseAbility that does not require them. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Consumable|GAS",
		meta = (EditCondition = "ItemType == EASItemType::Consumable", EditConditionHides))
	TArray<TSoftClassPtr<UGameplayEffect>> UseEffects;

	/** SetByCaller values and numeric use parameters, including throw/placement range, blast radius and barricade health/lifetime. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Consumable|GAS",
		meta = (EditCondition = "ItemType == EASItemType::Consumable", EditConditionHides, Categories = "Data"))
	TMap<FGameplayTag, float> EffectMagnitudes;

	/** At least one listed resource must be below maximum. Set explicitly for recovery GEs.
	 * Empty disables resource checks.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Consumable|GAS",
		meta = (EditCondition = "ItemType == EASItemType::Consumable", EditConditionHides))
	TArray<EASItemRecoveryResource> RecoveryResources;

	/** Relic equipped while this item is toggled on in the inventory. Required when ItemType is Relic. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Relic",
		meta = (EditCondition = "ItemType == EASItemType::Relic", EditConditionHides))
	TObjectPtr<UASRelicDefinition> RelicDefinition;

	/** 공격력과 상관없는 고정 피해. 공격력으로만 밸런싱하려면 0으로 두고 AttackPowerScale을 쓴다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon",
		meta = (ClampMin = "0.0", EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	float BaseDamage = 0.0f;
	
	/** 공격력 계수. 평타 피해 = (BaseDamage + 공격력 × AttackPowerScale) × (1 + 모듈 보너스). 스킬·몬스터와 같은 이름이다 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon",
		meta = (ClampMin = "0.0", EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	float AttackPowerScale = 0.0f;

	/** Minimum time between normal attacks, in seconds. The attack ability enforces this. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon|Attack",
		meta = (ClampMin = "0.01", Units = "s", EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	float AttackInterval = 0.5f;

	/** Normal attack reach in cm: melee reach or maximum bullet travel distance. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon|Attack",
		meta = (ClampMin = "0.0", Units = "cm", EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	float AttackRange = 200.0f;

	/** Damage effect used by the attack ability. Existing skills supply negative Data.Damage. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Item|Weapon|Effects",
		meta = (EditCondition = "ItemType == EASItemType::Weapon", EditConditionHides))
	TSoftClassPtr<UGameplayEffect> DamageEffectClass;

};
