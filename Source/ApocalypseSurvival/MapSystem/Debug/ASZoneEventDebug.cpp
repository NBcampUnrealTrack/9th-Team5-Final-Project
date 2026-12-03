#include "MapSystem/Debug/ASZoneEventDebug.h"

#if !UE_BUILD_SHIPPING
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"

#define LOCTEXT_NAMESPACE "ASZoneEventDebug"

namespace ASZoneEventDebug
{
	UASMapGameFlowComponent* FindMapFlow(const UWorld* World)
	{
		const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		return GameMode ? GameMode->FindComponentByClass<UASMapGameFlowComponent>() : nullptr;
	}

	UASZoneEffectComponent* FindZoneEffects(const UWorld* World)
	{
		const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		return GameMode ? GameMode->FindComponentByClass<UASZoneEffectComponent>() : nullptr;
	}

	FName FindPawnZoneId(const APawn* Pawn)
	{
		return Pawn ? UASMapFunctionLibrary::FindZoneIdAtLocation(Pawn, Pawn->GetActorLocation()) : NAME_None;
	}

	FText GetOutsideZoneMessage()
	{
		return LOCTEXT("OutsideZone", "구역 이벤트와 위험도 설정은 구역 안에서만 사용할 수 있습니다.");
	}

	FText GetReadyPhaseMessage()
	{
		return LOCTEXT("ReadyPhase", "매치 준비 단계에서는 구역 이벤트와 위험도 설정을 사용할 수 없습니다.");
	}

	FText GetMapNotRunningMessage()
	{
		return LOCTEXT("MapNotRunning", "매치가 진행 중일 때 구역 이벤트와 위험도 설정을 사용할 수 있습니다.");
	}

	FText StartInPlayerZone(const APlayerController& Player, FName EventId)
	{
		if (EventId.IsNone())
		{
			return LOCTEXT("MissingEventId", "시작할 구역 이벤트를 선택하세요.");
		}

		const FName ZoneId = FindPawnZoneId(Player.GetPawn());
		if (ZoneId.IsNone())
		{
			return GetOutsideZoneMessage();
		}

		UASZoneEffectComponent* Effects = FindZoneEffects(Player.GetWorld());
		if (!Effects || !Effects->StartDebugZoneEvent(EventId, ZoneId, 0.0f, {}))
		{
			return LOCTEXT("StartFailed", "구역 이벤트를 시작할 수 없습니다. 매치가 진행 중이고 이 맵에 등록된 이벤트인지 확인하세요.");
		}

		return FText::Format(LOCTEXT("Started", "{0} 구역에서 {1} 이벤트를 시작했습니다."),
			FText::FromName(ZoneId), FText::FromName(EventId));
	}

	FText StopInPlayerZone(const APlayerController& Player)
	{
		// 시작과 같이 서버가 가진 폰의 위치로 구역을 정한다.
		const FName ZoneId = FindPawnZoneId(Player.GetPawn());
		if (ZoneId.IsNone())
		{
			return GetOutsideZoneMessage();
		}

		UASZoneEffectComponent* Effects = FindZoneEffects(Player.GetWorld());
		const int32 StoppedCount = Effects ? Effects->StopDebugZoneEvents(ZoneId) : INDEX_NONE;
		if (StoppedCount == INDEX_NONE)
		{
			return LOCTEXT("StopFailed", "구역 이벤트를 종료할 수 없습니다. 매치가 진행 중인지 확인하세요.");
		}
		if (StoppedCount == 0)
		{
			return FText::Format(LOCTEXT("NothingToStop", "{0} 구역에 진행 중이거나 경고 중인 이벤트가 없습니다."),
				FText::FromName(ZoneId));
		}
		return FText::Format(LOCTEXT("Stopped", "{0} 구역에서 이벤트 {1}개를 종료했습니다."),
			FText::FromName(ZoneId), FText::AsNumber(StoppedCount));
	}

	FText SetDangerInPlayerZone(const APlayerController& Player, int32 DangerLevel)
	{
		const UWorld* World = Player.GetWorld();
		const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
		if (GameState && GameState->GetCurrentPhase() == EGamePhase::Ready)
		{
			return GetReadyPhaseMessage();
		}

		UASMapGameFlowComponent* Flow = FindMapFlow(World);
		if (!GameState || !Flow || !Flow->IsMapReady() || !Flow->IsMapRunning())
		{
			return GetMapNotRunningMessage();
		}

		const FName ZoneId = FindPawnZoneId(Player.GetPawn());
		if (ZoneId.IsNone())
		{
			return GetOutsideZoneMessage();
		}

		if (DangerLevel < ASMap::MinDangerLevel || DangerLevel > ASMap::MaxDangerLevel)
		{
			return LOCTEXT("InvalidDanger", "위험도는 1부터 5까지 설정할 수 있습니다.");
		}
		if (!Flow->DebugSetZoneDanger(ZoneId, DangerLevel))
		{
			return GetOutsideZoneMessage();
		}

		return FText::Format(LOCTEXT("DangerSet", "{0} 구역 위험도를 {1}(으)로 설정했습니다."),
			FText::FromName(ZoneId), FText::AsNumber(DangerLevel));
	}
}

#undef LOCTEXT_NAMESPACE
#endif
