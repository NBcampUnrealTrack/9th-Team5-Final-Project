// 맵 시스템 디버그 콘솔 명령. 모두 서버/호스트에서 실행하며 Shipping 빌드에는 포함하지 않는다.

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/IConsoleManager.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"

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
			UASMapGameFlowComponent* Flow = FindMapFlow(World);
			if (!Flow || Args.Num() != 2)
			{
				return;
			}

			FASMapPhaseContext Context;
			Context.Day = FCString::Atoi(*Args[0]);
			if (Context.Day < 1
				|| (!Args[1].Equals(TEXT("Day"), ESearchCase::IgnoreCase) && !Args[1].Equals(TEXT("Night"), ESearchCase::IgnoreCase)))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("Usage: DebugSetMapPhase <Day >= 1> <Day|Night>"));
				return;
			}
			Context.DayPhase = Args[1].Equals(TEXT("Night"), ESearchCase::IgnoreCase) ? EASDayPhase::Night : EASDayPhase::Day;
			Flow->HandlePhaseChanged(Context);
		}));

	static FAutoConsoleCommandWithWorldAndArgs ZoneEffectDumpCommand(
		TEXT("DebugShowZoneEffects"),
		TEXT("Log tracked zone effects on the server/host."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
			const UASZoneEffectComponent* Component = GameMode ? GameMode->FindComponentByClass<UASZoneEffectComponent>() : nullptr;
			if (Component)
			{
				Component->DumpState();
			}
			else
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: no zone effect component on the GameMode (server/host only)."));
			}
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
