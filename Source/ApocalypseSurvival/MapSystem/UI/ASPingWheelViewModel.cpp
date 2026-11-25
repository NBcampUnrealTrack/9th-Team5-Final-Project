#include "MapSystem/UI/ASPingWheelViewModel.h"

void UASPingWheelViewModel::ShowAt(FVector2D InPressScreenPosition, EASPingType InSelectedType)
{
	UE_MVVM_SET_PROPERTY_VALUE(PressScreenPosition, InPressScreenPosition);
	UE_MVVM_SET_PROPERTY_VALUE(SelectedType, InSelectedType);
	UE_MVVM_SET_PROPERTY_VALUE(bWheelVisible, true);
}

void UASPingWheelViewModel::Hide()
{
	UE_MVVM_SET_PROPERTY_VALUE(bWheelVisible, false);
}
