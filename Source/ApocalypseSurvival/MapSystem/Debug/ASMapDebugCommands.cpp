// 맵 시스템 디버그 콘솔 명령. Shipping 빌드에는 포함하지 않는다.

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/DefaultValueHelper.h"
#include "MapSystem/Debug/ASZoneEventDebug.h"
#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"

#if !UE_BUILD_SHIPPING
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Ping/ASPingInputSubsystem.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"

#include <type_traits>

namespace ASMapDebugCommandsPrivate
{
	UASMapGameFlowComponent* FindMapFlow(UWorld* World)
	{
		UASMapGameFlowComponent* Flow = ASZoneEventDebug::FindMapFlow(World);
		if (!Flow)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Map: no map manager in this world (commands run on the server/host)."));
		}
		return Flow;
	}

	UASZoneEffectComponent* FindZoneEffects(UWorld* World)
	{
		UASZoneEffectComponent* Component = ASZoneEventDebug::FindZoneEffects(World);
		if (!Component)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: no zone effect component on the GameMode (server/host only)."));
		}
		return Component;
	}

	FName FindLocalPlayerZoneId(UWorld* World)
	{
		return ASZoneEventDebug::FindPawnZoneId(UASMapFunctionLibrary::GetLocalPlayerPawn(World));
	}

	template <typename SubsystemType>
	void RunLocalToggle(const TArray<FString>& Args, UWorld* World, const TCHAR* CommandName,
		bool (SubsystemType::*IsEnabled)() const, void (SubsystemType::*SetEnabled)(bool))
	{
		if (Args.Num() > 1 || (Args.Num() == 1 && Args[0] != TEXT("0") && Args[0] != TEXT("1")))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: %s [0|1]"), CommandName);
			return;
		}

		const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		const APlayerController* Player = GameInstance ? GameInstance->GetFirstLocalPlayerController(World) : nullptr;
		const ULocalPlayer* LocalPlayer = Player && Player->GetWorld() == World ? Player->GetLocalPlayer() : nullptr;
		if (!LocalPlayer)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("%s: no local player in this world."), CommandName);
			return;
		}

		SubsystemType* Subsystem = nullptr;
		if constexpr (std::is_base_of_v<ULocalPlayerSubsystem, SubsystemType>)
		{
			Subsystem = LocalPlayer->GetSubsystem<SubsystemType>();
		}
		else
		{
			Subsystem = World->GetSubsystem<SubsystemType>();
		}

		if (!Subsystem)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("%s: required subsystem is unavailable."), CommandName);
			return;
		}

		const bool bEnabled = Args.IsEmpty() ? !(Subsystem->*IsEnabled)() : Args[0] == TEXT("1");
		(Subsystem->*SetEnabled)(bEnabled);
		UE_LOG(LogApocalypseSurvival, Log, TEXT("%s: %s"), CommandName, (Subsystem->*IsEnabled)() ? TEXT("ON") : TEXT("OFF"));
	}

	static FAutoConsoleCommandWithWorldAndArgs ShowAllCampsCommand(
		TEXT("DebugShowAllCamps"),
		TEXT("DebugShowAllCamps [0|1]: toggle all camp markers for the local player, or set their visibility."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunLocalToggle<UASMapViewModelSubsystem>, TEXT("DebugShowAllCamps"),
			&UASMapViewModelSubsystem::AreAllCampMarkersShown, &UASMapViewModelSubsystem::SetShowAllCampMarkers));

	static FAutoConsoleCommandWithWorldAndArgs ShowAllChestsCommand(
		TEXT("DebugShowAllChests"),
		TEXT("DebugShowAllChests [0|1]: toggle all loot chest markers for the local player, or set their visibility."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunLocalToggle<UASMapViewModelSubsystem>, TEXT("DebugShowAllChests"),
			&UASMapViewModelSubsystem::AreAllLootChestMarkersShown, &UASMapViewModelSubsystem::SetShowAllLootChestMarkers));

	static FAutoConsoleCommandWithWorldAndArgs SpawnRingCommand(
		TEXT("DebugSpawnRing"),
		TEXT("DebugSpawnRing [0|1]: toggle the night spawn ring for the local player, or set its visibility."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunLocalToggle<UASMapViewModelSubsystem>, TEXT("DebugSpawnRing"),
			&UASMapViewModelSubsystem::IsNightSpawnRingShown, &UASMapViewModelSubsystem::SetShowNightSpawnRing));

	static FAutoConsoleCommandWithWorldAndArgs PingTeleportCommand(
		TEXT("DebugPingTeleport"),
		TEXT("DebugPingTeleport [0|1]: toggle ping teleport for the local player, or set its enabled state."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunLocalToggle<UASPingInputSubsystem>, TEXT("DebugPingTeleport"),
			&UASPingInputSubsystem::IsPingTeleportEnabled, &UASPingInputSubsystem::SetPingTeleportEnabled));

	void RunZoneEventCommand(const TArray<FString>& Args, UWorld* World)
	{
		float FirstOptionalValue = 0.0f;
		const bool bHasZoneId = Args.Num() > 1 && !FDefaultValueHelper::ParseFloat(Args[1], FirstOptionalValue);
		const FName ZoneId = bHasZoneId ? FName(*Args[1]) : FindLocalPlayerZoneId(World);
		const int32 WarningIndex = bHasZoneId ? 2 : 1;
		const int32 DurationIndex = WarningIndex + 1;
		const bool bHasDuration = Args.Num() > DurationIndex;
		float Warning = bHasZoneId ? 0.0f : FirstOptionalValue;
		float Duration = 0.0f;
		if (Args.IsEmpty() || Args.Num() > DurationIndex + 1 || (!bHasZoneId && ZoneId.IsNone())
			|| (bHasZoneId && Args.Num() > WarningIndex && !FDefaultValueHelper::ParseFloat(Args[WarningIndex], Warning))
			|| !FMath::IsFinite(Warning) || Warning < 0.0f
			|| (bHasDuration && (!FDefaultValueHelper::ParseFloat(Args[DurationIndex], Duration) || !FMath::IsFinite(Duration) || Duration <= 0.0f)))
		{
			const FString ZoneHint = bHasZoneId ? FString() : FString::Printf(TEXT(" (local player must stand in a zone; current zone: %s)"), *ZoneId.ToString());
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugZoneEvent <EventId> [ZoneId] [WarningSeconds >= 0] [DurationSeconds >= UpdateInterval]%s"),
				*ZoneHint);
			return;
		}

		UASZoneEffectComponent* Component = FindZoneEffects(World);
		if (!Component)
		{
			return;
		}

		const UASZoneEffectDefinition* Definition = Component->ZoneEffectDefinition.Get();
		if (bHasDuration && IsValid(Definition) && Duration < Definition->UpdateInterval)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugZoneEvent: DurationSeconds must be at least UpdateInterval (%g s)."),
				Definition->UpdateInterval);
			return;
		}

		const TOptional<float> DurationSeconds = bHasDuration ? TOptional<float>(Duration) : TOptional<float>();
		if (!Component->StartDebugZoneEvent(FName(*Args[0]), ZoneId, Warning, DurationSeconds))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: could not start event '%s' in '%s' (requires a configured event and an existing zone in a running match)."),
				*Args[0], *ZoneId.ToString());
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs ZoneEventCommand(
		TEXT("DebugZoneEvent"),
		TEXT("DebugZoneEvent <EventId> [ZoneId] [WarningSeconds=0] [DurationSeconds=event.DurationSeconds]: start or replace a zone event on the server/host (default: the zone where the local player stands; DurationSeconds >= UpdateInterval)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunZoneEventCommand));

	static FAutoConsoleCommandWithWorldAndArgs ZoneEventStopCommand(
		TEXT("DebugZoneEventStop"),
		TEXT("DebugZoneEventStop [ZoneId|All]: stop running/warning zone events in the zone (default: the zone where the local player stands; All = every zone) on the server/host."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() > 1)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugZoneEventStop [ZoneId|All]"));
				return;
			}

			const bool bAll = !Args.IsEmpty() && Args[0].Equals(TEXT("All"), ESearchCase::IgnoreCase);
			const FName ZoneId = Args.IsEmpty() ? FindLocalPlayerZoneId(World) : FName(*Args[0]);
			if (!bAll && ZoneId.IsNone())
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugZoneEventStop: no zone (specify ZoneId or All, or stand in a zone)."));
				return;
			}

			UASZoneEffectComponent* Component = FindZoneEffects(World);
			if (!Component)
			{
				return;
			}

			const int32 Stopped = Component->StopDebugZoneEvents(bAll ? NAME_None : ZoneId);
			const FString ZoneName = bAll ? FString(TEXT("All")) : ZoneId.ToString();
			if (Stopped == INDEX_NONE)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: could not stop zone events in %s (requires an existing zone or All in a running match)."),
					*ZoneName);
				return;
			}
			UE_LOG(LogApocalypseSurvival, Log, TEXT("AS.Zone: stopped %d zone event(s) in %s"), Stopped, *ZoneName);
		}));

	static FAutoConsoleCommandWithWorldAndArgs ZoneDangerCommand(
		TEXT("DebugZoneDanger"),
		TEXT("DebugZoneDanger <1..5> [ZoneId]: set danger on the server/host (default: the zone where the local player stands)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			int32 DangerLevel = 0;
			if (Args.IsEmpty() || Args.Num() > 2 || !FDefaultValueHelper::ParseInt(Args[0], DangerLevel)
				|| DangerLevel < ASMap::MinDangerLevel || DangerLevel > ASMap::MaxDangerLevel)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugZoneDanger <1..5> [ZoneId]"));
				return;
			}

			const FName ZoneId = Args.Num() == 2 ? FName(*Args[1]) : FindLocalPlayerZoneId(World);
			if (ZoneId.IsNone())
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugZoneDanger: specify a ZoneId or stand in a zone."));
				return;
			}

			if (UASMapGameFlowComponent* Flow = FindMapFlow(World))
			{
				if (Flow->DebugSetZoneDanger(ZoneId, DangerLevel))
				{
					UE_LOG(LogApocalypseSurvival, Log, TEXT("DebugZoneDanger: set %s danger to %d."), *ZoneId.ToString(), DangerLevel);
				}
				else
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugZoneDanger: could not set danger in %s (requires an existing zone in a running match)."),
						*ZoneId.ToString());
				}
			}
		}));
}
#endif
