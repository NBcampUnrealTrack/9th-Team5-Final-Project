#pragma once

#include "CoreTypes.h"

class APlayerController;

namespace ASDeveloperAccess
{
	bool IsEnabled();
	bool IsDeveloperUIEnabled();
	bool HasDeveloperModeArgument(const TCHAR* CommandLine);
	bool CanUseGameplayCommands(const APlayerController* Player);
	void InitializeShippingCheats(APlayerController& Player);
}
