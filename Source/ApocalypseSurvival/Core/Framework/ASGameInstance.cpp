#include "Core/Framework/ASGameInstance.h"

#include "Core/Framework/ASSessionSubsystem.h"
#include "Engine/World.h"

TSubclassOf<UOnlineSession> UASGameInstance::GetOnlineSessionClass()
{
	return UASOnlineSession::StaticClass();
}

void UASOnlineSession::HandleDisconnect(UWorld* World, UNetDriver* NetDriver)
{
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	const auto* Sessions = Instance ? Instance->GetSubsystem<UASSessionSubsystem>() : nullptr;
	// The session subsystem finishes cleanup before opening the local lobby.
	if (Sessions && Sessions->IsReturningToPrivateLobby()) return;
	Super::HandleDisconnect(World, NetDriver);
}
