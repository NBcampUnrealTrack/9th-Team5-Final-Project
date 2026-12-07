#include "Core/UI/ASGameHUDWidget.h"

void UASGameHUDWidget::HideDownedStatus()
{
	if (WBP_DownedStatus)
	{
		// The downed widget updates its own visibility while the pawn is still downed.
		WBP_DownedStatus->SetRenderOpacity(0.0f);
	}
}
