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
		|| static_cast<uint8>(CoreStat) > static_cast<uint8>(EASModuleStat::ReviveTimeReduction))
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
	if (AbilitySet.IsNull())
	{
		const EASModuleStat Stat = Reaction.IsEnabled() ? Reaction.Stat : CoreStat;
		const bool bReducesTime = Stat == EASModuleStat::BasicSkillCooldownReduction || Stat == EASModuleStat::ReviveTimeReduction;
		const bool bReduction = bReducesTime || Stat == EASModuleStat::DamageReduction || Reaction.Action == EASModuleAction::ReduceEnemyDamage
			|| Reaction.Action == EASModuleAction::RefundMana || Reaction.Action == EASModuleAction::RefundStamina;
		const bool bRegenerates = (Reaction.Action >= EASModuleAction::RegenerateHealth && Reaction.Action <= EASModuleAction::RegenerateStamina)
			|| (Reaction.Action >= EASModuleAction::RegenerateAllyHealth && Reaction.Action <= EASModuleAction::RegenerateAllyStamina);
		const float PeakScale = bRegenerates ? (Reaction.Trigger == EASModuleTrigger::WhileCondition ? 10.0f : Reaction.Duration)
			: static_cast<float>(Reaction.MaxStacks * (Reaction.ScaleWithAllies ? 3 : 1));
		const EASModuleValueMode ExpectedMode = bReducesTime || Stat == EASModuleStat::DamageReduction
			? EASModuleValueMode::Flat : EASModuleValueMode::PercentOfBase;
		// A 1/11 reduction increases effective health or action frequency by at most 10%.
		const float Cap = bReduction ? 1.0f / 11.0f : 0.1f;
		if (ValueMode != ExpectedMode || CoreValue <= 0.0f || CoreValue * PeakScale > Cap + UE_SMALL_NUMBER)
		{
			OutError = TEXT("Module fixed effect must use ratio units and stay within its 10% performance budget.");
			return false;
		}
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

float FASModuleOptionBalanceRow::RollValue(FRandomStream& Random) const
{
	if (ValueStep == 0.0f)
	{
		const double Alpha = Random.FRand();
		return static_cast<float>((1.0 - Alpha) * MinValue + Alpha * MaxValue);
	}

	int32 MinIndex = 0;
	int32 MaxIndex = FMath::RoundToInt((static_cast<double>(MaxValue) - MinValue) / ValueStep);
	if (UpperBandChance > 0.0f)
	{
		const int32 UpperBandIndex = FMath::RoundToInt((static_cast<double>(UpperBandMinValue) - MinValue) / ValueStep);
		if (Random.FRand() < UpperBandChance) MinIndex = UpperBandIndex;
		else MaxIndex = UpperBandIndex - 1;
	}
	const int32 Index = Random.RandRange(MinIndex, MaxIndex);
	return FMath::Min(MaxValue, static_cast<float>(MinValue + static_cast<double>(ValueStep) * Index));
}

float FASModuleOptionBalanceRow::SnapValue(double Value) const
{
	Value = FMath::Clamp(Value, static_cast<double>(MinValue), static_cast<double>(MaxValue));
	if (ValueStep <= 0.0f) return static_cast<float>(Value);
	const double Index = FMath::RoundToDouble((Value - MinValue) / ValueStep);
	return FMath::Min(MaxValue, static_cast<float>(MinValue + static_cast<double>(ValueStep) * Index));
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
	if (!FMath::IsFinite(ValueStep) || ValueStep < 0.0f || !FMath::IsFinite(UpperBandChance)
		|| UpperBandChance < 0.0f || UpperBandChance > 1.0f || !FMath::IsFinite(UpperBandMinValue))
	{
		OutError = TEXT("Option value steps and upper band probability are invalid.");
		return false;
	}
	const auto IsAlignedStep = [this](float Value)
	{
		if (ValueStep <= 0.0f) return false;
		const double Steps = (static_cast<double>(Value) - MinValue) / ValueStep;
		const double Rounded = FMath::RoundToDouble(Steps);
		return Rounded >= 1.0 && Rounded <= MAX_int32 - 1 && FMath::IsNearlyEqual(Steps, Rounded, 1e-4);
	};
	if ((ValueStep > 0.0f && MaxValue > MinValue && !IsAlignedStep(MaxValue)) || (UpperBandChance > 0.0f
		&& (UpperBandMinValue <= MinValue || UpperBandMinValue > MaxValue || !IsAlignedStep(UpperBandMinValue))))
	{
		OutError = TEXT("Option maximum and upper band minimum must align with the steps from the minimum.");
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
