#include "Modules/UI/ASModulePresentation.h"
#include "Modules/Data/ASModuleSettings.h"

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
 default:return FText::GetEmpty();
 }
}
}

FASModulePresentation ASModulePresentation::Build(const FASModuleInstanceData& Instance)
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
	for (const auto& Option : Instance.Options)
	{
		const auto* Data = Settings->FindOption(Option.OptionId, Error);
		FText Label = Data ? Data->DisplayName : FText::FromName(Option.OptionId);
		const EASModuleStat Stat = Option.Stat != EASModuleStat::None ? Option.Stat : Data ? Data->Stat : EASModuleStat::None;
		if (Label.IsEmpty() || Label.ToString() == StaticEnum<EASModuleStat>()->GetNameStringByValue(static_cast<int64>(Stat)))
			if (const FText Friendly = StatLabel(Stat); !Friendly.IsEmpty()) Label = Friendly;
		Result.Options.Add(FText::Format(Option.Value >= 0
			? NSLOCTEXT("Modules", "Option", "{0}  +{1}") : NSLOCTEXT("Modules", "NegativeOption", "{0}  {1}"),
			Label, FText::AsNumber(Option.Value)));
	}
	Result.Effects = FText::Join(FText::FromString(TEXT("\n")), Result.Options);
	TArray<FText> Lines{Result.Name};
	if (!Result.Description.IsEmpty()) Lines.Add(Result.Description);
	Lines.Append(Result.Options);
	Result.Tooltip = FText::Join(FText::FromString(TEXT("\n")), Lines);
	return Result;
}
