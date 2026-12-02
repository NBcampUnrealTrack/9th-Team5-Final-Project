#include "MapSystem/Zone/ASMapStateComponent.h"

#include "GameFramework/Actor.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "Net/UnrealNetwork.h"

namespace
{
	FASZoneEventStatus GetEventStatus(const FASZoneEventState& Event, double ServerTime)
	{
		FASZoneEventStatus Status;
		Status.EventId = Event.EventId;
		Status.ZoneId = Event.ZoneId;
		Status.StartServerTime = Event.StartServerTime;
		Status.bWarning = ServerTime >= Event.WarningStartServerTime && ServerTime < Event.StartServerTime;
		Status.bActive = ServerTime >= Event.StartServerTime && ServerTime < Event.EndServerTime;
		if (Status.bWarning || Status.bActive)
		{
			Status.SecondsLeft = (Status.bWarning ? Event.StartServerTime : Event.EndServerTime) - ServerTime;
		}
		return Status;
	}
}

UASMapStateComponent::UASMapStateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UASMapStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UASMapStateComponent, Snapshot);
	DOREPLIFETIME(UASMapStateComponent, MapDefinition);
	DOREPLIFETIME(UASMapStateComponent, CampMarkers);
	DOREPLIFETIME(UASMapStateComponent, NightCampSpawnedCount);
	DOREPLIFETIME(UASMapStateComponent, LootChestMarkers);
	DOREPLIFETIME(UASMapStateComponent, ZoneEvents);
	DOREPLIFETIME(UASMapStateComponent, Pings);
}

bool UASMapStateComponent::GetZoneState(FName ZoneId, FASZoneRuntimeState& OutState) const
{
	if (const FASZoneRuntimeState* State = Snapshot.FindZone(ZoneId))
	{
		OutState = *State;
		return true;
	}
	return false;
}

void UASMapStateComponent::GetZoneEventStates(FName ZoneId, double ServerTime, TArray<FASZoneEventStatus>& Out) const
{
	Out.Reset();
	for (const FASZoneEventState& Event : ZoneEvents)
	{
		if (Event.ZoneId == ZoneId)
		{
			const FASZoneEventStatus Status = GetEventStatus(Event, ServerTime);
			if (Status.bWarning || Status.bActive)
			{
				Out.Add(Status);
			}
		}
	}
}

void UASMapStateComponent::ServerSetMapDefinition(UASMapDefinition* InMapDefinition)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		MapDefinition = InMapDefinition;
	}
}

void UASMapStateComponent::ServerWriteSnapshot(const FASMapStateSnapshot& NewSnapshot)
{
	// 바뀐 내용이 없으면 복제와 알림을 모두 생략한다.
	if (!GetOwner() || !GetOwner()->HasAuthority() || Snapshot == NewSnapshot)
	{
		return;
	}

	const FASMapStateSnapshot OldSnapshot = Snapshot;
	Snapshot = NewSnapshot;

	if (OldSnapshot.MatchId != Snapshot.MatchId || (OldSnapshot.bMapRunning && !Snapshot.bMapRunning))
	{
		if (UASPingSubsystem* PingSubsystem = UASPingSubsystem::Get(this))
		{
			PingSubsystem->ResetServerMatch();
		}
		ServerWritePings({});
	}

	// 리플리케이션은 클라이언트에서만 OnRep를 호출하므로 서버는 직접 브로드캐스트한다.
	BroadcastDifference(OldSnapshot, Snapshot);
}

void UASMapStateComponent::ServerWriteCampMarkers(const TArray<FASCampMarkerState>& NewCampMarkers)
{
	if (GetOwner() && GetOwner()->HasAuthority() && CampMarkers != NewCampMarkers)
	{
		CampMarkers = NewCampMarkers;
	}
}

void UASMapStateComponent::ServerWriteNightCampSpawnedCount(int32 NewCount)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		NightCampSpawnedCount = NewCount;
	}
}

void UASMapStateComponent::ServerWriteLootChestMarkers(const TArray<FASLootChestMarkerState>& NewLootChestMarkers)
{
	if (GetOwner() && GetOwner()->HasAuthority() && LootChestMarkers != NewLootChestMarkers)
	{
		LootChestMarkers = NewLootChestMarkers;
	}
}

void UASMapStateComponent::ServerWriteZoneEvents(const TArray<FASZoneEventState>& NewZoneEvents)
{
	if (GetOwner() && GetOwner()->HasAuthority() && ZoneEvents != NewZoneEvents)
	{
		ZoneEvents = NewZoneEvents;
	}
}

void UASMapStateComponent::ServerWritePings(const TArray<FASPingState>& NewPings)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Pings == NewPings)
	{
		return;
	}

	const TArray<FASPingState> OldPings = MoveTemp(Pings);
	Pings = NewPings;
	GetOwner()->ForceNetUpdate();
	OnRep_Pings(OldPings);
}

void UASMapStateComponent::OnRep_Pings(const TArray<FASPingState>& OldPings)
{
	if (UASPingSubsystem* PingSubsystem = UASPingSubsystem::Get(this))
	{
		PingSubsystem->BroadcastAddedPings(OldPings, Pings);
	}
}

void UASMapStateComponent::OnRep_Snapshot(const FASMapStateSnapshot& OldSnapshot)
{
	BroadcastDifference(OldSnapshot, Snapshot);
}

void UASMapStateComponent::BroadcastDifference(const FASMapStateSnapshot& OldSnapshot, const FASMapStateSnapshot& NewSnapshot)
{
	if (OldSnapshot.MatchId != NewSnapshot.MatchId)
	{
		OnMatchReset.Broadcast();
	}

	OnMapStateUpdated.Broadcast();
}
