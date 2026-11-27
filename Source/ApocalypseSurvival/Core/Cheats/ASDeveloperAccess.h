#pragma once

class APlayerController;

namespace ASDeveloperAccess
{
	bool IsEnabled();
	bool CanUseGameplayCommands(const APlayerController* Player);
	void InitializeShippingCheats(APlayerController& Player);
}
