// 맵 시스템 디버그 콘솔 명령. Shipping 빌드에는 포함하지 않는다.

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Misc/DefaultValueHelper.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"
#include "UObject/Class.h"

#if !UE_BUILD_SHIPPING
namespace ASMapDebugCommandsPrivate
{
	UASMapGameFlowComponent* FindMapFlow(UWorld* World)
	{
		const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		UASMapGameFlowComponent* Flow = GameMode ? GameMode->FindComponentByClass<UASMapGameFlowComponent>() : nullptr;
		if (!Flow)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Map: no map manager in this world (commands run on the server/host)."));
		}
		return Flow;
	}

	UASZoneEffectComponent* FindZoneEffects(UWorld* World)
	{
		const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		UASZoneEffectComponent* Component = GameMode ? GameMode->FindComponentByClass<UASZoneEffectComponent>() : nullptr;
		if (!Component)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: no zone effect component on the GameMode (server/host only)."));
		}
		return Component;
	}

	AASFogOfWarManager* FindFogManager(UWorld* World)
	{
		const UASVisionWorldSubsystem* Subsystem = UASVisionWorldSubsystem::Get(World);
		AASFogOfWarManager* Manager = Subsystem ? Subsystem->GetFogOfWarManager() : nullptr;
		if (!Manager || !Manager->HasAuthority())
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Vision: no authoritative fog manager in this world (commands run on the server/host)."));
			return nullptr;
		}
		return Manager;
	}

	static FAutoConsoleCommandWithWorldAndArgs PingCommand(
		TEXT("DebugPing"),
		TEXT("DebugPing <Default|Danger|OnMyWay|Help|Enemy> [X Y]: request a ping from the local player."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const int64 Type = Args.IsEmpty() ? INDEX_NONE : StaticEnum<EASPingType>()->GetValueByNameString(Args[0]);
			const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(World);
			FVector Location = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
			if (Type < 0 || Type > static_cast<int64>(EASPingType::Enemy)
				|| (Args.Num() != 1 && Args.Num() != 3)
				|| (Args.Num() == 3 && (!FDefaultValueHelper::ParseDouble(Args[1], Location.X)
					|| !FDefaultValueHelper::ParseDouble(Args[2], Location.Y) || Location.ContainsNaN())))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugPing <Default|Danger|OnMyWay|Help|Enemy> [X Y]"));
				return;
			}

			if (!Pawn && Args.Num() == 1)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugPing: a local pawn or explicit X Y is required."));
				return;
			}

			UASPingSubsystem* Subsystem = UASPingSubsystem::Get(World);
			if (!Subsystem || !Subsystem->RequestPing(static_cast<EASPingType>(Type), Location))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("DebugPing: ping requests are unavailable in this world."));
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs MapDumpCommand(
		TEXT("DebugShowMap"),
		TEXT("Log zone dangers and seed."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UASMapGameFlowComponent* Flow = FindMapFlow(World))
			{
				Flow->DumpState();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs MapStepCommand(
		TEXT("DebugSetMapPhase"),
		TEXT("DebugSetMapPhase <Day> <Day|Night>: send a step directly (bypasses the GameMode clock)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FASMapPhaseContext Context;
			if (Args.Num() != 2 || !FDefaultValueHelper::ParseInt(Args[0], Context.Day) || Context.Day < 1
				|| (!Args[1].Equals(TEXT("Day"), ESearchCase::IgnoreCase) && !Args[1].Equals(TEXT("Night"), ESearchCase::IgnoreCase)))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugSetMapPhase <Day >= 1> <Day|Night>"));
				return;
			}
			if (UASMapGameFlowComponent* Flow = FindMapFlow(World))
			{
				Context.DayPhase = Args[1].Equals(TEXT("Night"), ESearchCase::IgnoreCase) ? EASDayPhase::Night : EASDayPhase::Day;
				Flow->HandlePhaseChanged(Context);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs ZoneEffectDumpCommand(
		TEXT("DebugShowZoneEffects"),
		TEXT("Log tracked zone effects on the server/host."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (const UASZoneEffectComponent* Component = FindZoneEffects(World))
			{
				Component->DumpState();
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs ZoneRadiationCommand(
		TEXT("DebugZoneRadiation"),
		TEXT("DebugZoneRadiation <Value 0..100>: set radiation for all living players on the server/host."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			float Value = 0.0f;
			if (Args.Num() != 1 || !FDefaultValueHelper::ParseFloat(Args[0], Value) || !FMath::IsFinite(Value)
				|| Value < 0.0f || Value > UASRadiationAttributeSet::MaxRadiation)
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugZoneRadiation <Value 0..100>"));
				return;
			}
			if (UASZoneEffectComponent* Component = FindZoneEffects(World))
			{
				Component->SetDebugRadiation(Value);
			}
		}));

	FName FindLocalPlayerZoneId(UWorld* World)
	{
		const APawn* Pawn = UASMapFunctionLibrary::GetLocalPlayerPawn(World);
		return Pawn ? UASMapFunctionLibrary::FindZoneIdAtLocation(World, Pawn->GetActorLocation()) : NAME_None;
	}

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

	static FAutoConsoleCommandWithWorldAndArgs VisionWallCommand(
		TEXT("DebugSetWallOcclusion"),
		TEXT("DebugSetWallOcclusion [0|1]: toggle wall occlusion for all players (default 1)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AASFogOfWarManager* Manager = FindFogManager(World);
			if (!Manager)
			{
				return;
			}
			if (Args.Num() > 1 || (Args.Num() == 1 && Args[0] != TEXT("0") && Args[0] != TEXT("1")))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugSetWallOcclusion [0|1]"));
				return;
			}
			Manager->SetWallOcclusionEnabled(Args.Num() == 0 || Args[0] == TEXT("1"));
		}));

	static FAutoConsoleCommandWithWorldAndArgs RevealMapCommand(
		TEXT("DebugRevealMap"),
		TEXT("DebugRevealMap <0|1>: reveal the whole map for all players; 0 restores normal vision."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AASFogOfWarManager* Manager = FindFogManager(World);
			if (!Manager) return;
			if (Args.Num() != 1 || (Args[0] != TEXT("0") && Args[0] != TEXT("1")))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugRevealMap <0|1>"));
				return;
			}
			Manager->SetDebugMapRevealed(Args[0] == TEXT("1"));
		}));

	static FAutoConsoleCommandWithWorldAndArgs VisionNightCommand(
		TEXT("DebugSetNightVision"),
		TEXT("DebugSetNightVision <0|1>: blend day/night vision on the server."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			AASFogOfWarManager* Manager = FindFogManager(World);
			if (!Manager)
			{
				return;
			}
			if (Args.Num() != 1 || (Args[0] != TEXT("0") && Args[0] != TEXT("1")))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugSetNightVision <0|1>"));
				return;
			}
			Manager->SetNight(Args[0] == TEXT("1"));
		}));
}
#endif
