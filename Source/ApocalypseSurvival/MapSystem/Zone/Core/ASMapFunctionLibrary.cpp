#include "MapSystem/Zone/Core/ASMapFunctionLibrary.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Zone/Core/ASMapDefinition.h"
#include "MapSystem/Zone/Core/ASMapStateComponent.h"
#include "MapSystem/Zone/Core/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/ASMapZone.h"

bool UASMapFunctionLibrary::LevelHasMapZones(const UObject* WorldContextObject)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	return World && TActorIterator<AASMapZone>(World);
}

UASMapStateComponent* UASMapFunctionLibrary::GetMapStateComponent(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? GameState->FindComponentByClass<UASMapStateComponent>() : nullptr;
}

UASMapDefinition* UASMapFunctionLibrary::GetMapDefinition(const UObject* WorldContextObject)
{
	const UASMapStateComponent* MapState = GetMapStateComponent(WorldContextObject);
	return MapState ? MapState->GetMapDefinition() : nullptr;
}

FName UASMapFunctionLibrary::FindZoneIdAtLocation(const UObject* WorldContextObject, const FVector& Location)
{
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(WorldContextObject);
	return Subsystem ? Subsystem->FindZoneIdAtLocation(Location) : NAME_None;
}

FASZoneHudInfo UASMapFunctionLibrary::GetZoneHudInfo(const UObject* WorldContextObject, FName ZoneId)
{
	FASZoneHudInfo Info;

	if (ZoneId.IsNone())
	{
		return Info;
	}

	const UASMapStateComponent* MapState = GetMapStateComponent(WorldContextObject);
	if (!MapState)
	{
		return Info;
	}

	const FASMapStateSnapshot& Snapshot = MapState->GetSnapshot();
	if (!Snapshot.bMapReady)
	{
		return Info;
	}
	const FASZoneRuntimeState* State = Snapshot.FindZone(ZoneId);
	if (!State)
	{
		return Info;
	}

	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(WorldContextObject);
	const AASMapZone* Zone = Subsystem ? Subsystem->FindZone(ZoneId) : nullptr;
	const UASMapDefinition* Definition = MapState->GetMapDefinition();

	Info.bInZone = true;
	Info.ZoneId = ZoneId;
	Info.DisplayName = Zone ? Zone->GetDisplayName() : FText::FromName(ZoneId);
	Info.DangerLevel = State->DangerLevel;
	Info.DangerColor = Definition ? Definition->GetDangerColor(Info.DangerLevel) : FLinearColor::White;

	return Info;
}

FASZoneHudInfo UASMapFunctionLibrary::GetZoneHudInfoAtLocation(const UObject* WorldContextObject, const FVector& Location)
{
	return GetZoneHudInfo(WorldContextObject, FindZoneIdAtLocation(WorldContextObject, Location));
}

APawn* UASMapFunctionLibrary::GetLocalPlayerPawn(const UObject* WorldContextObject)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (const APlayerController* Controller = It->Get(); Controller && Controller->IsLocalController())
			{
				return Controller->GetPawn();
			}
		}
	}
	return nullptr;
}
