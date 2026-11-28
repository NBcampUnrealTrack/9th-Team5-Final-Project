#include "MapSystem/UI/ASPingWheelViewModel.h"

void UASPingWheelViewModel::ShowAt(FVector2D InPressScreenPosition, EASPingType InSelectedType)
{
	if (!bWheelVisible || PressScreenPosition != InPressScreenPosition)
	{
		WheelCenterScreenPosition = InPressScreenPosition;
	}
	UE_MVVM_SET_PROPERTY_VALUE(PressScreenPosition, InPressScreenPosition);
	UE_MVVM_SET_PROPERTY_VALUE(SelectedType, InSelectedType);
	if (UE_MVVM_SET_PROPERTY_VALUE(bWheelVisible, true))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetJammedLabelVisibility);
	}
}

void UASPingWheelViewModel::Hide()
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bWheelVisible, false))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetJammedLabelVisibility);
	}
}

void UASPingWheelViewModel::SetJammed(bool bInJammed)
{
	if (UE_MVVM_SET_PROPERTY_VALUE(bJammed, bInJammed))
	{
		UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GetJammedLabelVisibility);
	}
}

ESlateVisibility UASPingWheelViewModel::GetJammedLabelVisibility() const
{
	return bJammed && bWheelVisible ? ESlateVisibility::Visible : ESlateVisibility::Collapsed;
}
