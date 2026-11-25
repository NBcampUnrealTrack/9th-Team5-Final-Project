#include "MapSystem/UI/ASPingWheelOptionWidget.h"

#include "Components/Border.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "MapSystem/Ping/ASPingSubsystem.h"

void UASPingWheelOptionWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	if (Label)
	{
		Label->SetText(UASPingSubsystem::GetTypeLabel(PingType));
	}
	if (Icon)
	{
		const bool bHasIcon = IconBrush.GetResourceObject() || !IconBrush.GetResourceName().IsNone();
		if (bHasIcon)
		{
			Icon->SetBrush(IconBrush);
		}
		Icon->SetVisibility(bHasIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	SetSelected(false);
}

void UASPingWheelOptionWidget::SetSelected(bool bSelected)
{
	if (!Frame || !Fill || !Label)
	{
		return;
	}

	FLinearColor TypeColor = UASPingSubsystem::GetTypeColor(PingType);
	TypeColor.A = bSelected ? 1.0f : UnselectedFrameAlpha;
	Frame->SetBrushColor(TypeColor);
	Fill->SetBrushColor(bSelected ? TypeColor : UnselectedFillColor);
	const FLinearColor LabelColor = bSelected && TypeColor.GetLuminance() > DarkTextLuminance
		? SelectedDarkTextColor : TextColor;
	Label->SetColorAndOpacity(LabelColor);
	if (Icon)
	{
		Icon->SetColorAndOpacity(LabelColor);
	}
}
