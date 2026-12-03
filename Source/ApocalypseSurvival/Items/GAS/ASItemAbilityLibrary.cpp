#include "Items/GAS/ASItemAbilityLibrary.h"

#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/GAS/ASItemEffects.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Skills/ASSkillTags.h"
#include "Modules/GAS/ASModuleStatEffect.h"
#include "Relics/ASRelicComponent.h"
#include "GAS/Attributes/ASCombatAttributeSet.h"

UASItemInstance* UASItemAbilityLibrary::GetItemFromSourceObject(UObject* SourceObject)
{
	return IsValid(SourceObject) ? Cast<UASItemInstance>(SourceObject) : nullptr;
}

UASItemDefinition* UASItemAbilityLibrary::GetItemDefinitionFromSourceObject(UObject* SourceObject)
{
	const UASItemInstance* Item = GetItemFromSourceObject(SourceObject);
	UASItemDefinition* Definition = Item ? Item->GetItemDefinition() : nullptr;
	return IsValid(Definition) ? Definition : nullptr;
}

UASItemDefinition* UASItemAbilityLibrary::GetWeaponDefinitionFromSourceObject(UObject* SourceObject)
{
	UASItemDefinition* Definition = GetItemDefinitionFromSourceObject(SourceObject);
	return Definition && Definition->ItemType == EASItemType::Weapon ? Definition : nullptr;
}

UASInventoryComponent* UASItemAbilityLibrary::GetInventoryFromSourceObject(UObject* SourceObject)
{
	UASItemInstance* Item = GetItemFromSourceObject(SourceObject);
	return Item ? Item->GetTypedOuter<UASInventoryComponent>() : nullptr;
}

UAbilitySystemComponent* UASItemAbilityLibrary::ResolveInventoryAbilitySystem(const UASInventoryComponent* Inventory, APawn* Avatar)
{
	if (!IsValid(Inventory) || !IsValid(Avatar)
		|| (Inventory->GetOwner() != Avatar && Inventory->GetOwner() != Avatar->GetController()
			&& Inventory->GetOwner() != Avatar->GetPlayerState())) return nullptr;
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Avatar, true);
	if (!ASC && Avatar->GetPlayerState()) ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Avatar->GetPlayerState(), true);
	return IsValid(ASC) && ASC->GetAvatarActor() == Avatar ? ASC : nullptr;
}

TArray<FGameplayEffectSpecHandle> UASItemAbilityLibrary::MakeWeaponHitEffectSpecs(
	UObject* SourceObject, UAbilitySystemComponent* SourceASC, const float AdditionalDamage)
{
	return MakeWeaponHitEffectSpecs(SourceObject, SourceASC, AdditionalDamage, 0.0f);
}

TArray<FGameplayEffectSpecHandle> UASItemAbilityLibrary::MakeWeaponHitEffectSpecs(
	UObject* SourceObject, UAbilitySystemComponent* SourceASC, const float AdditionalDamage, const float ModuleDamageBonus)
{
	TArray<FGameplayEffectSpecHandle> Result;
	const UASItemDefinition* Definition = GetWeaponDefinitionFromSourceObject(SourceObject);
	UASInventoryComponent* Inventory = GetInventoryFromSourceObject(SourceObject);
	if (!Definition || !Inventory || !IsValid(SourceASC)
		|| !IsValid(SourceASC->GetOwnerActor()) || !SourceASC->GetOwnerActor()->HasAuthority()
		|| ResolveInventoryAbilitySystem(Inventory, Cast<APawn>(SourceASC->GetAvatarActor())) != SourceASC) return Result;
	UClass* DamageClass = Definition->DamageEffectClass.IsNull()
		? UASItemDamageEffect::StaticClass() : Definition->DamageEffectClass.Get();
	if (!DamageClass) return Result;
	FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
	Context.AddSourceObject(SourceObject);
	FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(DamageClass, 1.0f, Context);
	if (!Spec.IsValid()) return Result;
	// 평타 피해 표시: ASCombatTargetSubsystem이 보고 평타 적중 이벤트(Event.Hit.Dealt)를 보낸다 (피흡 등)
	Spec.Data->AddDynamicAssetTag(ASGameplayTags::Attack_Basic);
	// [2번 유물] 평타 1회 = 이 함수 1회(같은 프레임 반복 호출은 1회로 묶음). 3타째 배율을 스펙에 굽는다.
	float BasicAttackMultiplier = 1.0f;
	if (UASRelicComponent* Relics = UASRelicComponent::FindRelicComponent(SourceASC->GetOwnerActor()))
	{
		BasicAttackMultiplier = Relics->ConsumeBasicAttackMultiplier();
	}
	// 무기 피해 = (BaseDamage + 공격력 × AttackPowerScale) × (1 + 모듈 보너스) + 추가 피해, 그 뒤 유물 배율
	const float WeaponHitDamage = GetWeaponHitDamage(Definition, SourceASC);
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage,
		-FMath::Max(0.0f, Definition->BaseDamage * (1.0f + UASModulePercentStatEffect::GetAttackBonusRatio(SourceASC)) + AdditionalDamage)
			* BasicAttackMultiplier * (1.0f + FMath::Clamp(ModuleDamageBonus, 0.0f, 0.1f)));
		-FMath::Max(0.0f, WeaponHitDamage * (1.0f + UASModulePercentStatEffect::GetAttackBonusRatio(SourceASC)) + AdditionalDamage) * BasicAttackMultiplier);
	Result.Add(Spec);
	return Result;
}

float UASItemAbilityLibrary::GetWeaponHitDamage(const UASItemDefinition* Definition, const UAbilitySystemComponent* SourceASC)
{
	if (!Definition)
	{
		return 0.0f;
	}
	const float AttackPower = SourceASC
		? SourceASC->GetNumericAttribute(UASCombatAttributeSet::GetAttackPowerAttribute())
		: 0.0f;
	return FMath::Max(0.0f, Definition->BaseDamage + AttackPower * Definition->AttackPowerScale);
}