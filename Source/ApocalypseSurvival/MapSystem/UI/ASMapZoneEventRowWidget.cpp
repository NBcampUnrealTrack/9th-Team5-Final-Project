#include "MapSystem/UI/ASMapZoneEventRowWidget.h"

#include "Components/TextBlock.h"
#include "MapSystem/UI/ASMapViewModel.h"

void UASMapZoneEventRowWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (NameText)
	{
		DefaultNameColor = NameText->GetColorAndOpacity();
	}
}

void UASMapZoneEventRowWidget::SetEntry(const FASZoneEventPanelEntry& Entry)
{
	const bool bActive = Entry.State == EASZoneEventPanelState::Active;
	if (NameText)
	{
		NameText->SetText(Entry.Name);
		NameText->SetColorAndOpacity(bActive ? FSlateColor(ActiveColor) : DefaultNameColor);
	}
	if (StatusText)
	{
		const FLinearColor& Color = bActive ? ActiveColor
			: (Entry.State == EASZoneEventPanelState::Warning ? WarningColor : IdleColor);
		StatusText->SetText(Entry.Status);
		StatusText->SetColorAndOpacity(FSlateColor(Color));
	}
	if (DescText)
	{
		DescText->SetText(Entry.Description);
		DescText->SetVisibility(Entry.Description.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}
