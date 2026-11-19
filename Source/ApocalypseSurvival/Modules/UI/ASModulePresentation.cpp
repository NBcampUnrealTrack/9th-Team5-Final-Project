#include "Modules/UI/ASModulePresentation.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/ASModuleOptionValues.h"

namespace
{
FText StatLabel(EASModuleStat Stat)
{
 switch(Stat)
 {
 case EASModuleStat::AttackPower:return NSLOCTEXT("Modules","StatAttackPower","공격력");
 case EASModuleStat::MaxHealth:return NSLOCTEXT("Modules","StatMaxHealth","최대 체력");
 case EASModuleStat::MaxMana:return NSLOCTEXT("Modules","StatMaxMana","최대 마나");
 case EASModuleStat::MaxStamina:return NSLOCTEXT("Modules","StatMaxStamina","최대 스태미나");
 case EASModuleStat::MoveSpeed:return NSLOCTEXT("Modules","StatMoveSpeed","이동 속도");
 case EASModuleStat::DamageReduction:return NSLOCTEXT("Modules","StatDamageReduction","피해 감소율 (%p)");
 default:return FText::GetEmpty();
 }
}
}

FASModulePresentation ASModulePresentation::Build(const FASModuleInstanceData& Instance)
{
	return BuildWithAbilitySystem(Instance, nullptr);
}

FASModulePresentation ASModulePresentation::BuildWithAbilitySystem(const FASModuleInstanceData& Instance, const UAbilitySystemComponent* ASC)
{
	FASModulePresentation Result;
	if (Instance.IsEmpty())
	{
		Result.Name = NSLOCTEXT("Modules", "Empty", "장착 없음");
		Result.Tooltip = Result.Name;
		return Result;
	}
	const UASModuleSettings* Settings = GetDefault<UASModuleSettings>();
	FString Error;
	const auto* Definition = Settings->FindModule(Instance.ModuleId, Error);
	Result.Name = Definition ? Definition->DisplayName : FText::FromName(Instance.ModuleId);
	if (Definition)
	{
		Result.Description = Definition->Description;
		switch (Definition->Category)
		{
		case EASModuleCategory::Attack: Result.Category = NSLOCTEXT("Modules", "AttackCategory", "공격"); break;
		case EASModuleCategory::Skill: Result.Category = NSLOCTEXT("Modules", "SkillCategory", "스킬"); break;
		case EASModuleCategory::Survival: Result.Category = NSLOCTEXT("Modules", "SurvivalCategory", "생존"); break;
		default: Result.Category = NSLOCTEXT("Modules", "UtilityCategory", "유틸리티"); break;
		}
	}
	TArray<FASModuleEffectiveOption> EffectiveOptions;
	ASModuleOptionValues::Resolve(Instance, *Settings, ASC, EffectiveOptions, Error);
	FNumberFormattingOptions NumberFormat;
	NumberFormat.SetMaximumFractionalDigits(2);
	for (const auto& Effective : EffectiveOptions)
	{
		const auto& Option = Instance.Options[Effective.RollIndex];
		const auto* Data = Settings->FindOption(Option.OptionId, Error);
		FText Label = Data ? Data->DisplayName : FText::FromName(Option.OptionId);
		const EASModuleStat Stat = Effective.Stat;
		if (Label.IsEmpty() || Label.ToString() == StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(Stat)))
			if (const FText Friendly = StatLabel(Stat); !Friendly.IsEmpty()) Label = Friendly;
		const FText Value = Stat == EASModuleStat::DamageReduction
			? FText::AsNumber(Effective.Ratio * 100.0f, &NumberFormat) : FText::AsPercent(Effective.Ratio, &NumberFormat);
		Result.Options.Add(FText::Format(Effective.Ratio >= 0
			? NSLOCTEXT("Modules", "Option", "{0}  +{1}") : NSLOCTEXT("Modules", "NegativeOption", "{0}  {1}"),
			Label, Value));
	}
	Result.Effects = FText::Join(FText::FromString(TEXT("\n")), Result.Options);
	TArray<FText> Lines{Result.Name};
	if (!Result.Description.IsEmpty()) Lines.Add(Result.Description);
	Lines.Append(Result.Options);
	Result.Tooltip = FText::Join(FText::FromString(TEXT("\n")), Lines);
	return Result;
}
