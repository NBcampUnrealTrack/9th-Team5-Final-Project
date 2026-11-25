#include "MapSystem/UI/ASPingWheelOptionWidget.h"

#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "MapSystem/Ping/ASPingSubsystem.h"

void UASPingWheelOptionWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	if (Label)
	{
		Label->SetText(UASPingSubsystem::GetTypeLabel(PingType));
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
	Label->SetColorAndOpacity(bSelected && TypeColor.GetLuminance() > DarkTextLuminance
		? SelectedDarkTextColor : TextColor);
}
