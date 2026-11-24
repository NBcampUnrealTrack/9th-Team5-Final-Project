#include "MapSystem/Zone/ASMapStateComponent.h"

#include "GameFramework/Actor.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "Net/UnrealNetwork.h"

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
	DOREPLIFETIME(UASMapStateComponent, LootChestMarkers);
	DOREPLIFETIME(UASMapStateComponent, Sandstorms);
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

bool UASMapStateComponent::GetSandstormState(FName ZoneId, double ServerTime,
	bool& bWarning, bool& bActive, double& SecondsLeft) const
{
	bWarning = false;
	bActive = false;
	SecondsLeft = 0.0;
	const FASZoneSandstormState* Storm = Sandstorms.FindByPredicate([ZoneId](const FASZoneSandstormState& Candidate)
	{
		return Candidate.ZoneId == ZoneId;
	});
	if (!Storm)
	{
		return false;
	}

	bWarning = ServerTime >= Storm->WarningStartServerTime && ServerTime < Storm->StartServerTime;
	bActive = ServerTime >= Storm->StartServerTime && ServerTime < Storm->EndServerTime;
	if (bWarning || bActive)
	{
		SecondsLeft = (bWarning ? Storm->StartServerTime : Storm->EndServerTime) - ServerTime;
	}
	return bWarning || bActive;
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

void UASMapStateComponent::ServerWriteLootChestMarkers(const TArray<FASLootChestMarkerState>& NewLootChestMarkers)
{
	if (GetOwner() && GetOwner()->HasAuthority() && LootChestMarkers != NewLootChestMarkers)
	{
		LootChestMarkers = NewLootChestMarkers;
	}
}

void UASMapStateComponent::ServerWriteSandstorms(const TArray<FASZoneSandstormState>& NewSandstorms)
{
	if (GetOwner() && GetOwner()->HasAuthority() && Sandstorms != NewSandstorms)
	{
		Sandstorms = NewSandstorms;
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
