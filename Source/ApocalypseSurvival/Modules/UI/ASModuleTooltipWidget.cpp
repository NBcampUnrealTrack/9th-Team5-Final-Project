#include "Modules/UI/ASModuleTooltipWidget.h"
#include "Modules/UI/ASModulePresentation.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"

void UASModuleTooltipWidget::Attach(UUserWidget* Target, const FASModulePresentation& Details, UTexture2D* Icon)
{
	if (!Target) return;
	Target->SetToolTipText(FText::GetEmpty());
	Target->SetToolTip(nullptr);
	UWidget* Root = Target->GetRootWidget();
	if (Root) { Root->SetToolTipText(FText::GetEmpty()); Root->SetToolTip(nullptr); }
	if (auto* Card = CreateWidget<UASModuleTooltipWidget>(Target, GetDefault<UASFrontendSettings>()->ModuleTooltipWidgetClass.LoadSynchronous()))
	{
		Card->SetDetails(Details, Icon);
		Target->SetToolTip(Card);
		if (Root) Root->SetToolTip(Card);
	}
}

void UASModuleTooltipWidget::SetDetails(const FASModulePresentation& Details, UTexture2D* Icon)
{
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (ModuleNameText) ModuleNameText->SetText(Details.Name);
	if (CategoryText) CategoryText->SetText(Details.Category);
	if (DescriptionText) DescriptionText->SetText(Details.Description);
	if (OptionsText) OptionsText->SetText(Details.Effects);
	if (OptionsSection) OptionsSection->SetVisibility(Details.Effects.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (IconFallback) IconFallback->SetVisibility(Icon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	if (ModuleIcon)
	{
		ModuleIcon->SetBrushFromTexture(Icon);
		ModuleIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}
