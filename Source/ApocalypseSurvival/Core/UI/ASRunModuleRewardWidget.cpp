#include "Core/UI/ASRunModuleRewardWidget.h"
#include "Components/TextBlock.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/UI/ASModulePresentation.h"
#include "Modules/UI/ASModuleTooltipWidget.h"

void UASRunModuleRewardWidget::SetReward(const FASModuleInstanceData& Module)
{
	const auto Presentation = ASModulePresentation::Build(Module);
	if (ModuleNameText) ModuleNameText->SetText(Presentation.Name);
	if (ModuleEffectsText) ModuleEffectsText->SetText(Presentation.Effects.IsEmpty() ? Presentation.Category
		: FText::Join(FText::FromString(TEXT("\n")), TArray<FText>{Presentation.Category, Presentation.Effects}));
	FString Error;
	const auto* Definition = GetDefault<UASModuleSettings>()->FindModule(Module.ModuleId, Error);
	if (ModuleIcon)
	{
		auto* Texture = Definition ? Definition->Icon.LoadSynchronous() : nullptr;
		ModuleIcon->SetBrushFromTexture(Texture);
		ModuleIcon->SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	UASModuleTooltipWidget::Attach(this, Presentation, Definition ? Definition->Icon.LoadSynchronous() : nullptr);
}
