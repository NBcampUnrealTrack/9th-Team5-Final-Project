#include "Core/Combat/ASElementStatusLibrary.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASElementStatusEffects.h"
#include "Core/Combat/ASElementTags.h"
#include "GAS/ASAbilityTags.h"
#include "Skills/ASSkillTags.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageEffect.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Element/ASMassElementStatusSubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "Engine/World.h"

namespace ASElementStatusPrivate
{
	/** 같은 상태이상이 이미 있으면 지우고 새로 건다 (시간만 갱신, 중첩 없음). */
	void ApplyStatusEffect(UAbilitySystemComponent& TargetASC, AActor* Instigator,
		const TSubclassOf<UGameplayEffect> EffectClass, const float Duration, const float DamagePerTick = 0.0f,
		const bool bFromMassMonster = false)
	{
		if (!EffectClass || Duration <= 0.0f)
		{
			return;
		}
		TargetASC.RemoveActiveGameplayEffectBySourceEffect(EffectClass, nullptr);

		// 공격자를 Instigator로 넣는다. 약화 배율과 처치 판정이 공격자 기준으로 동작한다.
		FGameplayEffectContextHandle EffectContext = TargetASC.MakeEffectContext();
		EffectContext.AddInstigator(Instigator, Instigator);
		if (bFromMassMonster)
		{
			// Mass may have no instigator actor, so preserve the origin of its periodic damage in the context.
			EffectContext.AddSourceObject(GetDefault<UASMassMonsterDamageEffect>());
		}
		const FGameplayEffectSpecHandle Spec = TargetASC.MakeOutgoingSpec(EffectClass, 1.0f, EffectContext);
		if (!Spec.IsValid())
		{
			return;
		}
		Spec.Data->SetDuration(Duration, true);
		
		// 상태 태그는 Spec에 직접 붙인다. C++ GE 생성자의 InheritableOwnedTagsContainer는 UE5.3 이후 반영되지 않는다.
		FGameplayTag StatusTag;
		if (EffectClass == UASElementBurnEffect::StaticClass())
		{
			StatusTag = ASGameplayTags::Debuff_Element_Burn;
		}
		else if (EffectClass == UASElementFrozenEffect::StaticClass())
		{
			StatusTag = ASGameplayTags::Debuff_Element_Frozen;
		}
		else if (EffectClass == UASElementMarkedEffect::StaticClass())
		{
			StatusTag = ASGameplayTags::Debuff_Element_Marked;
		}
		else if (EffectClass == UASElementWeakenedEffect::StaticClass())
		{
			StatusTag = ASGameplayTags::Debuff_Element_Weakened;
		}
		else if (EffectClass == UASElementFreezeCooldownEffect::StaticClass())
		{
			StatusTag = ASGameplayTags::Cooldown_Element_Freeze;
		}
		if (StatusTag.IsValid())
		{
			Spec.Data->DynamicGrantedTags.AddTag(StatusTag);
		}
		if (!FMath::IsNearlyZero(DamagePerTick))
		{
			Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -FMath::Abs(DamagePerTick));
		}
		TargetASC.ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
	}

	bool RollHardCC(const UASCombatImpactSettings& Settings)
	{
		return FMath::FRand() < Settings.HardCCChance;
	}
}

FASCombatImpactContext UASElementStatusLibrary::ResolveElementImpact(const FASCombatImpactContext& BaseContext,
	const EASStaggerResistance TargetResistance, const bool bTargetIsPlayer)
{
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	if (BaseContext.Element != EASElement::Earth || !Settings)
	{
		return BaseContext;
	}

	FASCombatImpactContext Result = BaseContext;
	if (bTargetIsPlayer)
	{
		// 플레이어: 넘어뜨리지 않고 짧은 강한 경직. 연속 경직은 기존 보호 시간이 막는다.
		if (Result.Preset != EASImpactPreset::Knockdown)
		{
			Result.Preset = EASImpactPreset::Heavy;
		}
	}
	else if (TargetResistance == EASStaggerResistance::Normal && ASElementStatusPrivate::RollHardCC(*Settings))
	{
		// 일반 몬스터만 확률로 넘어뜨린다. 엘리트·보스는 원래 Preset 그대로 (하드 CC 면역).
		Result.Preset = EASImpactPreset::Knockdown;
	}
	return Result;
}

void UASElementStatusLibrary::ApplyElementStatusToActor(AActor* Target, AActor* Instigator, const EASElement Element)
{
	ApplyElementStatusToActorInternal(Target, Instigator, Element, false);
}

void UASElementStatusLibrary::ApplyMassMonsterElementStatusToActor(AActor* Target, AActor* DamageCauser, const EASElement Element)
{
	ApplyElementStatusToActorInternal(Target, DamageCauser, Element, true);
}

void UASElementStatusLibrary::ApplyElementStatusToActorInternal(AActor* Target, AActor* Instigator,
	const EASElement Element, const bool bFromMassMonster)
{
	if (!IsValid(Target) || !Target->HasAuthority() || Element == EASElement::None)
	{
		return;
	}

	UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	if (!TargetASC || !Settings
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed))
	{
		return;
	}

	const AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(Target);
	const AASMonsterCharacter* MonsterSource = Cast<AASMonsterCharacter>(Instigator);
	if (Player && (bFromMassMonster || MonsterSource || TargetASC->HasMatchingGameplayTag(ASGameplayTags::State_Grabbed))
		&& Player->ShouldBlockZombieGrabDamage(MonsterSource))
	{
		// An incoming burn must not remove or refresh the player's earlier periodic effect.
		return;
	}
	switch (Element)
	{
	case EASElement::Fire:
		ASElementStatusPrivate::ApplyStatusEffect(*TargetASC, Instigator, UASElementBurnEffect::StaticClass(),
			Settings->BurnDuration, Settings->BurnDamagePerTick, bFromMassMonster);
		break;

	case EASElement::Ice:
		// 빙결은 플레이어만. Actor 몬스터(엘리트·보스)는 하드 CC 면역이다.
		if (Player
			&& !TargetASC->HasMatchingGameplayTag(ASGameplayTags::Cooldown_Element_Freeze)
			&& ASElementStatusPrivate::RollHardCC(*Settings))
		{
			ASElementStatusPrivate::ApplyStatusEffect(*TargetASC, Instigator, UASElementFrozenEffect::StaticClass(),
				Settings->PlayerFreezeDuration);
			ASElementStatusPrivate::ApplyStatusEffect(*TargetASC, Instigator, UASElementFreezeCooldownEffect::StaticClass(),
				Settings->PlayerFreezeDuration + Settings->FreezeReapplyCooldown);
		}
		break;

	case EASElement::Light:
		ASElementStatusPrivate::ApplyStatusEffect(*TargetASC, Instigator, UASElementMarkedEffect::StaticClass(),
			Settings->MarkedDuration);
		break;

	case EASElement::Dark:
		ASElementStatusPrivate::ApplyStatusEffect(*TargetASC, Instigator, UASElementWeakenedEffect::StaticClass(),
			Settings->WeakenedDuration);
		break;

	case EASElement::Earth:
		// 대지는 상태이상 GE 없이 ResolveElementImpact에서 경직으로 처리한다.
	case EASElement::None:
	default:
		break;
	}
}

void UASElementStatusLibrary::ApplyAmmoSlowToActor(AASMonsterCharacter& Target, const FASAmmoMonsterControl& Control)
{
	const UASMonsterDefinition* Definition = Target.GetMonsterDefinition();
	if (!Control.AppliesSlow() || !Target.HasAuthority() || Target.IsDead() || !Definition
		|| Definition->StaggerResistance != EASStaggerResistance::Normal)
	{
		return;
	}

	UAbilitySystemComponent* ASC = Target.GetAbilitySystemComponent();
	if (!ASC) return;
	const FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UASAmmoSlowEffect::StaticClass(), 1.0f, ASC->MakeEffectContext());
	if (!Spec.IsValid()) return;
	Spec.Data->SetDuration(Control.Duration, true);
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_AmmoSlowMultiplier,
		FMath::Clamp(Control.MoveSpeedMultiplier, 0.01f, 1.0f));
	ASC->RemoveActiveGameplayEffectBySourceEffect(UASAmmoSlowEffect::StaticClass(), nullptr);
	ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}

void UASElementStatusLibrary::HandleDamageEffectExecuted(const FGameplayEffectSpec& DamageSpec, AActor* TargetAvatar)
{
	if (!IsValid(TargetAvatar) || !TargetAvatar->HasAuthority())
	{
		return;
	}

	// 화상 주기 피해처럼 상태이상 GE 자신이 준 피해는 다시 상태이상을 만들지 않는다.
	if (DamageSpec.Def && DamageSpec.Def->IsA<UASElementStatusEffectBase>())
	{
		return;
	}

	// Actor 몬스터(엘리트·보스)의 공격만 처리한다. 플레이어 공격은 CombatTargetSubsystem, Mass 공격은 DamageBridge가 처리한다.
	AASMonsterCharacter* SourceMonster = Cast<AASMonsterCharacter>(DamageSpec.GetContext().GetInstigator());
	if (!SourceMonster)
	{
		SourceMonster = Cast<AASMonsterCharacter>(DamageSpec.GetContext().GetEffectCauser());
	}
	if (!SourceMonster || SourceMonster == TargetAvatar)
	{
		return;
	}

	const UASMonsterDefinition* SourceDefinition = SourceMonster->GetMonsterDefinition();
	if (!SourceDefinition || SourceDefinition->Element == EASElement::None)
	{
		return;
	}

	ApplyElementStatusToActor(TargetAvatar, SourceMonster, SourceDefinition->Element);

	// 대지 속성 몬스터에게 맞은 플레이어는 짧은 강한 경직
	if (SourceDefinition->Element == EASElement::Earth)
	{
		if (AASPlayerCharacter* Player = Cast<AASPlayerCharacter>(TargetAvatar))
		{
			FASCombatImpactContext EarthContext;
			EarthContext.Element = EASElement::Earth;
			EarthContext.HitLocation = Player->GetActorLocation();
			EarthContext.HitDirection = (Player->GetActorLocation() - SourceMonster->GetActorLocation()).GetSafeNormal();
			Player->ApplyImpactReaction(ResolveElementImpact(EarthContext, EASStaggerResistance::Normal, true));
		}
	}
}

float UASElementStatusLibrary::GetDamageTakenMultiplier(const UAbilitySystemComponent* TargetASC)
{
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	return TargetASC && Settings && TargetASC->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Marked)
		? FMath::Max(1.0f, Settings->MarkedDamageTakenMultiplier)
		: 1.0f;
}

float UASElementStatusLibrary::GetDamageDealtMultiplier(const UAbilitySystemComponent* SourceASC)
{
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	return SourceASC && Settings && SourceASC->HasMatchingGameplayTag(ASGameplayTags::Debuff_Element_Weakened)
		? FMath::Clamp(Settings->WeakenedDamageDealtMultiplier, 0.0f, 1.0f)
		: 1.0f;
}

// ---------- Mass 몬스터 ----------

void UASElementStatusLibrary::ApplyElementStatusToMass(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
	const EASElement Element, const EASStaggerResistance Resistance, const double CurrentTimeSeconds)
{
	FASMassElementStatusFragment* Status = EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity);
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	if (!Status || !Settings || Element == EASElement::None)
	{
		return;
	}

	switch (Element)
	{
	case EASElement::Fire:
	{
		// 화상 중에 다시 맞으면 끝나는 시간만 늘리고 피해 주기는 유지한다.
		Status->BurnEndTimeSeconds = CurrentTimeSeconds + Settings->BurnDuration;
		const auto* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		Status->BurnInstigator = Health ? Health->LastDamageInstigator : FASTargetHandle();
		if (Status->NextBurnTickTimeSeconds <= CurrentTimeSeconds)
		{
			Status->NextBurnTickTimeSeconds = CurrentTimeSeconds + 1.0;
		}
		if (UWorld* World = EntityManager.GetWorld())
		{
			if (UASMassElementStatusSubsystem* StatusSubsystem = World->GetSubsystem<UASMassElementStatusSubsystem>())
			{
				StatusSubsystem->RegisterBurningEntity(Entity);
			}
		}
		break;
	}

	case EASElement::Ice:
	{
		// 일반 몬스터만, 재적용 대기가 지났을 때 확률로. 기존 경직 시간을 늘려 이동·공격 Processor가 건너뛰게 한다.
		const bool bCooldownReady = Status->FrozenEndTimeSeconds <= 0.0
			|| CurrentTimeSeconds >= Status->FrozenEndTimeSeconds + Settings->FreezeReapplyCooldown;
		if (Resistance != EASStaggerResistance::Normal || !bCooldownReady
			|| !ASElementStatusPrivate::RollHardCC(*Settings))
		{
			break;
		}
		Status->FrozenEndTimeSeconds = CurrentTimeSeconds + Settings->MonsterFreezeDuration;
		if (FASMassMonsterHitReactionFragment* HitReaction =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHitReactionFragment>(Entity))
		{
			HitReaction->ReactionEndTimeSeconds = FMath::Max(HitReaction->ReactionEndTimeSeconds, Status->FrozenEndTimeSeconds);
		}
		if (FASMassMonsterCombatFragment* Combat = EntityManager.GetFragmentDataPtr<FASMassMonsterCombatFragment>(Entity))
		{
			// 진행 중인 공격 패턴(돌진 등)을 끊는다. 경직 처리와 같은 방식.
			Combat->AttackState = EASMassMonsterAttackState::Ready;
			Combat->PhaseEndTimeSeconds = 0.0;
		}
		break;
	}

	case EASElement::Light:
		Status->MarkedEndTimeSeconds = CurrentTimeSeconds + Settings->MarkedDuration;
		break;

	case EASElement::Dark:
		Status->WeakenedEndTimeSeconds = CurrentTimeSeconds + Settings->WeakenedDuration;
		break;

	case EASElement::Earth:
		// 대지는 ResolveElementImpact에서 넘어뜨림(경직)으로 처리한다.
	case EASElement::None:
	default:
		break;
	}
}

void UASElementStatusLibrary::ApplyHitStatusToMass(FMassEntityManager& EntityManager, const FMassEntityHandle& Entity,
	const FASCombatImpactContext& Impact, const EASStaggerResistance Resistance, const double CurrentTimeSeconds)
{
	ApplyElementStatusToMass(EntityManager, Entity, Impact.GetStatusElement(), Resistance, CurrentTimeSeconds);
	if (Resistance == EASStaggerResistance::Normal && Impact.AmmoControl.AppliesSlow())
	{
		if (auto* Status = EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity))
		{
			Status->AmmoSlowEndTimeSeconds = CurrentTimeSeconds + Impact.AmmoControl.Duration;
			Status->AmmoSlowMultiplier = FMath::Clamp(Impact.AmmoControl.MoveSpeedMultiplier, 0.01f, 1.0f);
		}
	}
}

float UASElementStatusLibrary::GetMassDamageTakenMultiplier(FMassEntityManager& EntityManager,
	const FMassEntityHandle& Entity, const double CurrentTimeSeconds)
{
	const FASMassElementStatusFragment* Status = EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity);
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	return Status && Settings && CurrentTimeSeconds < Status->MarkedEndTimeSeconds
		? FMath::Max(1.0f, Settings->MarkedDamageTakenMultiplier)
		: 1.0f;
}

float UASElementStatusLibrary::GetMassDamageDealtMultiplier(const FMassExecutionContext& Context,
	const FMassEntityHandle& Entity, const double CurrentTimeSeconds)
{
	FMassEntityManager& EntityManager = Context.GetEntityManagerChecked();
	const FASMassElementStatusFragment* Status = EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity);
	const UASCombatImpactSettings* Settings = GetDefault<UASCombatImpactSettings>();
	return Status && Settings && CurrentTimeSeconds < Status->WeakenedEndTimeSeconds
		? FMath::Clamp(Settings->WeakenedDamageDealtMultiplier, 0.0f, 1.0f)
		: 1.0f;
}
