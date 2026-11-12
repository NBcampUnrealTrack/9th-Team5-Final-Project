#include "Modules/UI/ASModulePresentation.h"
#include "Modules/Data/ASModuleSettings.h"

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
		Result.Options.Add(FText::Format(Option.Value >= 0
			? NSLOCTEXT("Modules", "Option", "{0}  +{1}") : NSLOCTEXT("Modules", "NegativeOption", "{0}  {1}"),
			Data ? Data->DisplayName : FText::FromName(Option.OptionId), FText::AsNumber(Option.Value)));
	}
	Result.Effects = FText::Join(FText::FromString(TEXT("\n")), Result.Options);
	TArray<FText> Lines{Result.Name};
	if (!Result.Description.IsEmpty()) Lines.Add(Result.Description);
	Lines.Append(Result.Options);
	Result.Tooltip = FText::Join(FText::FromString(TEXT("\n")), Lines);
	return Result;
}
