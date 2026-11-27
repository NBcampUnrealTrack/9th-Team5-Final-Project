#include "Core/Framework/ASGameInstance.h"

#include "Core/Cheats/ASDeveloperAccess.h"
#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/Console.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Misc/OutputDeviceRedirector.h"

TSubclassOf<UOnlineSession> UASGameInstance::GetOnlineSessionClass()
{
	return UASOnlineSession::StaticClass();
}

void UASGameInstance::OnStart()
{
	Super::OnStart();
#if UE_BUILD_SHIPPING
	UGameViewportClient* Viewport = GetGameViewportClient();
	if (!Viewport || Viewport->ViewportConsole || !ASDeveloperAccess::IsEnabled()) return;
	// Installed Shipping builds omit automatic console creation. Reuse the engine's console on opt-in.
	Viewport->ViewportConsole = NewObject<UConsole>(Viewport);
	if (GLog) GLog->AddOutputDevice(Viewport->ViewportConsole);
#endif
}

void UASOnlineSession::HandleDisconnect(UWorld* World, UNetDriver* NetDriver)
{
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	const auto* Sessions = Instance ? Instance->GetSubsystem<UASSessionSubsystem>() : nullptr;
	// The session subsystem finishes cleanup before opening the local lobby.
	if (Sessions && Sessions->IsReturningToPrivateLobby()) return;
	Super::HandleDisconnect(World, NetDriver);
}
