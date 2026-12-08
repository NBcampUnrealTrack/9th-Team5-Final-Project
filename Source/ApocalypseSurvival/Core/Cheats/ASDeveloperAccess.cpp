#include "Core/Cheats/ASDeveloperAccess.h"

#include "Core/Cheats/ASCheatManager.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

bool ASDeveloperAccess::IsEnabled()
{
#if UE_BUILD_SHIPPING
	return FParse::Param(FCommandLine::Get(), TEXT("DeveloperMode"));
#else
	return true;
#endif
}

bool ASDeveloperAccess::CanUseGameplayCommands(const APlayerController* Player)
{
#if UE_BUILD_SHIPPING
	// A remote connection cannot opt itself into gameplay changes on the host.
	return IsEnabled() && IsValid(Player) && Player->HasAuthority() && Player->IsLocalController();
#else
	return true;
#endif
}

void ASDeveloperAccess::InitializeShippingCheats(APlayerController& Player)
{
#if UE_BUILD_SHIPPING
	if (!CanUseGameplayCommands(&Player) || Player.CheatManager) return;
	Player.CheatManager = NewObject<UASCheatManager>(&Player);
	Player.CheatManager->InitCheatManager();
#endif
}

bool ASDeveloperAccess::IsDeveloperUIEnabled()
{
#if UE_BUILD_SHIPPING
	return HasDeveloperModeArgument(FCommandLine::Get());
#else
	return true;
#endif
}

bool ASDeveloperAccess::HasDeveloperModeArgument(const TCHAR* CommandLine)
{
	return FParse::Param(CommandLine, TEXT("DeveloperMode"));
}
