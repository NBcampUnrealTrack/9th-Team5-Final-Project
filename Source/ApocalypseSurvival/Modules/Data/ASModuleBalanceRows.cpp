#include "Modules/Data/ASModuleBalanceRows.h"

#include "Abilities/GameplayAbility.h"
#include "GAS/ASAbilitySet.h"
#include "GameplayEffect.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FName FASModuleBalanceRow::GetCoreEffectIdentity() const
{
	if (Reaction.IsEnabled()) return Reaction.GetIdentity();
	// A renamed stat-only row is still the same effect, regardless of its legacy ID or magnitude.
	if (CoreStat != EASModuleStat::None && AbilitySet.IsNull())
		return FName(StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(CoreStat)));
	return CoreEffectId.IsNone() ? FName(StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(CoreStat))) : CoreEffectId;
}

bool FASModuleBalanceRow::Validate(FString& OutError) const
{
	OutError.Reset();
	if (PerformanceTier < 1 || PerformanceTier > 4)
	{
		OutError = TEXT("Module performance tier must be between 1 and 4.");
		return false;
	}
	if (!FMath::IsFinite(CoreValue) || static_cast<uint8>(Category) > static_cast<uint8>(EASModuleCategory::Utility)
		|| static_cast<uint8>(ValueMode) > static_cast<uint8>(EASModuleValueMode::PercentOfBase)
		|| static_cast<uint8>(CoreStat) > static_cast<uint8>(EASModuleStat::DamageReduction))
	{
		OutError = TEXT("Module category, core stat, or core value is invalid.");
		return false;
	}
	if (!Reaction.Validate(OutError)) return false;
	if (ValueMode == EASModuleValueMode::PercentOfBase &&
		(CoreStat == EASModuleStat::DamageReduction || !AbilitySet.IsNull()
		|| (Reaction.Action == EASModuleAction::StatBonus && Reaction.Stat == EASModuleStat::DamageReduction)))
	{
		OutError = TEXT("Damage reduction uses percentage points; special AbilitySets require explicit flat magnitudes.");
		return false;
	}
	if (Reaction.IsEnabled() && (CoreStat != EASModuleStat::None || !AbilitySet.IsNull() || CoreValue <= 0.0f))
	{
		OutError = TEXT("A reaction module requires a positive CoreValue and must not also grant a CoreStat or AbilitySet.");
		return false;
	}
	if (CoreStat == EASModuleStat::None && !Reaction.IsEnabled() && (AbilitySet.IsNull() || CoreEffectId.IsNone()))
	{
		OutError = TEXT("A module requires a CoreStat, or a special AbilitySet with a CoreEffectId.");
		return false;
	}
	if (AbilitySet.IsNull()) return true;
	const UASAbilitySet* Set = AbilitySet.LoadSynchronous();
	if (!Set || (Set->GetGrantedAbilities().IsEmpty() && Set->GetGrantedEffects().IsEmpty()))
	{
		OutError = TEXT("The special module AbilitySet must exist and contain an ability or effect.");
		return false;
	}
	for (const FASAbilitySet_GameplayAbility& Entry : Set->GetGrantedAbilities())
	{
		if (!Entry.Ability || Entry.Ability->HasAnyClassFlags(CLASS_Abstract) || Entry.AbilityLevel < 1)
		{
			OutError = TEXT("Module abilities require a concrete class and a positive level.");
			return false;
		}
	}
	for (const FASAbilitySet_GameplayEffect& Entry : Set->GetGrantedEffects())
	{
		const UGameplayEffect* Effect = Entry.GameplayEffect ? Entry.GameplayEffect->GetDefaultObject<UGameplayEffect>() : nullptr;
		if (!Effect || !FMath::IsFinite(Entry.EffectLevel) || Entry.EffectLevel <= 0.0f
			|| Effect->DurationPolicy != EGameplayEffectDurationType::Infinite
			|| Effect->Period.GetValueAtLevel(Entry.EffectLevel) != 0.0f
			|| Effect->GetStackingType() != EGameplayEffectStackingType::None)
		{
			OutError = TEXT("Equipment effects must be Infinite, non-periodic, non-stacking, and have a positive level. Use abilities for triggered effects.");
			return false;
		}
	}
	return true;
}

bool FASModuleOptionBalanceRow::Validate(FString& OutError) const
{
	OutError.Reset();
	if (Stat == EASModuleStat::None || static_cast<uint8>(Stat) > static_cast<uint8>(EASModuleStat::DamageReduction)
		|| static_cast<uint8>(ValueMode) > static_cast<uint8>(EASModuleValueMode::PercentOfBase)
		|| (ValueMode == EASModuleValueMode::PercentOfBase && Stat == EASModuleStat::DamageReduction)
		|| !FMath::IsFinite(MinValue) || !FMath::IsFinite(MaxValue) || MinValue > MaxValue
		|| !FMath::IsFinite(Weight) || Weight < 0.0f)
	{
		OutError = TEXT("Option requires a stat, finite MinValue <= MaxValue, and a finite non-negative Weight.");
		return false;
	}
	return true;
}

#if WITH_EDITOR
namespace
{
template <typename T>
EDataValidationResult ValidateRow(const T& Row, FDataValidationContext& Context)
{
	FString Error;
	if (!Row.Validate(Error)) { Context.AddError(FText::FromString(Error)); return EDataValidationResult::Invalid; }
	return EDataValidationResult::Valid;
}
}
EDataValidationResult FASModuleBalanceRow::IsDataValid(FDataValidationContext& Context) const { return ValidateRow(*this, Context); }
EDataValidationResult FASModuleOptionBalanceRow::IsDataValid(FDataValidationContext& Context) const { return ValidateRow(*this, Context); }
#endif
