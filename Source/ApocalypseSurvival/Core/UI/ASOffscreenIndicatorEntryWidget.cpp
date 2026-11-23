#include "Core/UI/ASOffscreenIndicatorEntryWidget.h"

#include "Components/Image.h"
#include "Components/TextBlock.h"

void UASOffscreenIndicatorEntryWidget::SetEntry(const FASOffscreenIndicatorEntry& Entry)
{
	if (ArrowImage)
	{
		ArrowImage->SetRenderTransformAngle(Entry.AngleDegrees);
		ArrowImage->SetColorAndOpacity(Entry.Color);
	}
	if (TintImage)
	{
		TintImage->SetColorAndOpacity(Entry.Color);
	}
	if (NameText)
	{
		NameText->SetText(FText::FromString(Entry.Name));
		NameText->SetColorAndOpacity(Entry.Color);
	}
}
