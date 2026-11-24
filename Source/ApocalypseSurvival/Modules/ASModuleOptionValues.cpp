#include "Modules/ASModuleOptionValues.h"

#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/GAS/ASModuleStatEffect.h"

namespace
{
float GetBaseStat(const FGameplayAttribute& Attribute, const UAbilitySystemComponent* ASC)
{
	if (ASC && ASC->HasAttributeSetForAttribute(Attribute)) return ASC->GetNumericAttributeBase(Attribute);
	const UAttributeSet* Defaults = Cast<UAttributeSet>(Attribute.GetAttributeSetClass()->GetDefaultObject());
	return Attribute.GetNumericValue(Defaults);
}
}

bool ASModuleOptionValues::Resolve(const FASModuleInstanceData& Instance, const UASModuleSettings& Settings,
	const UAbilitySystemComponent* ASC, TArray<FASModuleEffectiveOption>& OutOptions, FString& OutError)
{
	OutOptions.Reset(); OutError.Reset();
	for (int32 Index = 0; Index < Instance.Options.Num(); ++Index)
	{
		const auto& Roll = Instance.Options[Index];
		EASModuleStat Stat;
		if (!Settings.ResolveOptionStat(Roll, Stat, OutError))
		{
			OutOptions.Reset(); return false;
		}
		float Ratio = Roll.Value;
		if (Roll.ValueMode == EASModuleValueMode::Flat && Stat != EASModuleStat::DamageReduction)
		{
			const FGameplayAttribute Attribute = UASModuleStatEffect::GetStatAttribute(Stat);
			if (!Attribute.IsValid()) { OutError = TEXT("The option has no supported attribute."); OutOptions.Reset(); return false; }
			const float Base = GetBaseStat(Attribute, ASC);
			Ratio = Base > 0.0f ? Roll.Value / Base : 0.0f;
		}
		OutOptions.Add({Index, Stat, FMath::Clamp(Ratio, -Settings.MaxOptionRatio, Settings.MaxOptionRatio)});
	}
	return true;
}

bool ASModuleOptionValues::RebalanceSavedRoll(FASModuleOptionRoll& Roll, const UASModuleSettings& Settings, FString& OutError)
{
	FASResolvedModuleOption Rule;
	if (!Settings.ResolveOptionBalanceRule(Roll, Rule, OutError)) return false;
	double Value = Roll.Value;
	if (Roll.ValueMode != Rule.Data.ValueMode && Rule.Data.Stat != EASModuleStat::DamageReduction)
	{
		const FGameplayAttribute Attribute = UASModuleStatEffect::GetStatAttribute(Rule.Data.Stat);
		const double Base = Attribute.IsValid() ? GetBaseStat(Attribute, nullptr) : 0.0;
		if (!FMath::IsFinite(Base) || Base <= 0.0)
		{
			OutError = FString::Printf(TEXT("Saved option %s cannot be converted without a positive base stat."), *Roll.OptionId.ToString());
			return false;
		}
		Value = Rule.Data.ValueMode == EASModuleValueMode::PercentOfBase ? Value / Base : Value * Base;
	}
	Roll.OptionId = Rule.OptionId;
	Roll.Stat = Rule.Data.Stat;
	Roll.ValueMode = Rule.Data.ValueMode;
	Roll.Value = Rule.Data.SnapValue(Value);
	return true;
}
