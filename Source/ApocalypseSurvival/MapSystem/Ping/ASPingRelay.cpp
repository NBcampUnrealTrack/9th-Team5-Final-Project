#include "MapSystem/Ping/ASPingRelay.h"

#include "GameFramework/PlayerController.h"
#include "MapSystem/Ping/ASPingSubsystem.h"

AASPingRelay::AASPingRelay()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	PrimaryActorTick.bCanEverTick = false;
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
}

void AASPingRelay::ServerRequestPing_Implementation(EASPingType Type, FVector_NetQuantize Location)
{
	if (UASPingSubsystem* Subsystem = UASPingSubsystem::Get(this))
	{
		Subsystem->HandleServerRequest(Cast<APlayerController>(GetOwner()), Type, Location);
	}
}

void AASPingRelay::ServerRequestPingTeleport_Implementation(EASPingType Type, FVector_NetQuantize Location)
{
#if !UE_BUILD_SHIPPING
	if (UASPingSubsystem* Subsystem = UASPingSubsystem::Get(this))
	{
		Subsystem->HandleServerRequest(Cast<APlayerController>(GetOwner()), Type, Location, true);
	}
#endif
}
