#include "MapSystem/UI/ASPingWheelOptionWidget.h"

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
	if (!Label)
	{
		return;
	}

	Label->SetColorAndOpacity(bSelected ? SelectedTextColor : TextColor);
	if (Icon)
	{
		// 선택한 칸은 종류 색으로 강조되므로 아이콘을 글자색으로 바꿔 대비를 유지한다.
		FLinearColor TypeColor = UASPingSubsystem::GetTypeColor(PingType);
		TypeColor.A = UnselectedIconOpacity;
		Icon->SetColorAndOpacity(bSelected ? SelectedTextColor : TypeColor);
	}
}
