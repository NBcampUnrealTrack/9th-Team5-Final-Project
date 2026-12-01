#include "MapSystem/Debug/ASZoneEventDebug.h"

#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"

#define LOCTEXT_NAMESPACE "ASZoneEventDebug"

namespace ASZoneEventDebug
{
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
		return LOCTEXT("OutsideZone", "구역 안으로 이동한 뒤 이벤트를 시작하세요.");
	}

	FText StartInZone(const APlayerController& Player, FName EventId, FName ZoneId)
	{
		if (EventId.IsNone())
		{
			return LOCTEXT("MissingEventId", "사용법: DebugStartZoneEvent <EventId> [ZoneId]");
		}

		if (ZoneId.IsNone())
		{
			// 구역을 생략하면 서버가 가진 폰의 위치로 판정한다.
			ZoneId = FindPawnZoneId(Player.GetPawn());
			if (ZoneId.IsNone())
			{
				return GetOutsideZoneMessage();
			}
		}

		const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(&Player);
		const FASMapStateSnapshot* Snapshot = State ? &State->GetSnapshot() : nullptr;
		if (Snapshot && Snapshot->bMapReady && Snapshot->bMapRunning && !Snapshot->FindZone(ZoneId))
		{
			return FText::Format(LOCTEXT("UnknownZone", "현재 맵에 {0} 구역이 없습니다."), FText::FromName(ZoneId));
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
			return LOCTEXT("OutsideZoneStop", "구역 안으로 이동한 뒤 이벤트를 종료하세요.");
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
}

#undef LOCTEXT_NAMESPACE
#endif
