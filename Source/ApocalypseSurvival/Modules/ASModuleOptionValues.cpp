#include "Modules/ASModuleOptionValues.h"

#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/GAS/ASModuleStatEffect.h"

bool ASModuleOptionValues::Resolve(const FASModuleInstanceData& Instance, const UASModuleSettings& Settings,
	const UAbilitySystemComponent* ASC, TArray<FASModuleEffectiveOption>& OutOptions, FString& OutError)
{
	OutOptions.Reset(); OutError.Reset();
	float PositiveTotal = 0.0f;
	for (int32 Index = 0; Index < Instance.Options.Num(); ++Index)
	{
		const auto& Roll = Instance.Options[Index];
		EASModuleStat Stat;
		if (!FMath::IsFinite(Roll.Value) || !Settings.ResolveOptionStat(Roll, Stat, OutError))
		{
			if (OutError.IsEmpty()) OutError = TEXT("The saved option value is not finite.");
			OutOptions.Reset(); return false;
		}
		float Ratio = Roll.Value;
		if (Roll.ValueMode == EASModuleValueMode::Flat && Stat != EASModuleStat::DamageReduction)
		{
			const FGameplayAttribute Attribute = UASModuleStatEffect::GetStatAttribute(Stat);
			if (!Attribute.IsValid()) { OutError = TEXT("The option has no supported attribute."); OutOptions.Reset(); return false; }
			const UAttributeSet* Defaults = Cast<UAttributeSet>(Attribute.GetAttributeSetClass()->GetDefaultObject());
			const float Base = ASC && ASC->HasAttributeSetForAttribute(Attribute)
				? ASC->GetNumericAttributeBase(Attribute) : Attribute.GetNumericValue(Defaults);
			Ratio = Base > 0.0f ? Roll.Value / Base : 0.0f;
		}
		Ratio = FMath::Clamp(Ratio, -Settings.MaxOptionRatio, Settings.MaxOptionRatio);
		OutOptions.Add({Index, Stat, Ratio});
		PositiveTotal += FMath::Max(0.0f, Ratio);
	}
	const float Scale = PositiveTotal > Settings.MaxOptionRatio ? Settings.MaxOptionRatio / PositiveTotal : 1.0f;
	for (auto& Option : OutOptions) if (Option.Ratio > 0.0f) Option.Ratio *= Scale;
	return true;
}
