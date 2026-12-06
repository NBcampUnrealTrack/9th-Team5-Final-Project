#include "MapSystem/Zone/ASMapStateComponent.h"

#include "AbilitySystemComponent.h"
#include "Core/Loading/ASMonsterAssetPreloadSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GAS/ASAbilityTags.h"
#include "MapSystem/Ping/ASPingSubsystem.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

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
	DOREPLIFETIME(UASMapStateComponent, DeathMarkers);
}

void UASMapStateComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	if (!World || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	// 플레이어 목록 변경 알림이 없으므로 새로 들어온 플레이어는 주기적으로 찾는다.
	World->GetTimerManager().SetTimer(DeathWatchTimer, this, &UASMapStateComponent::RefreshDeathWatches, 1.0f, true);
	RefreshDeathWatches();
}

void UASMapStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathWatchTimer);
	}
	for (const auto& Pair : DeathWatches)
	{
		if (UAbilitySystemComponent* AbilitySystem = Pair.Value.AbilitySystem.Get())
		{
			AbilitySystem->RegisterGameplayTagEvent(ASGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
				.Remove(Pair.Value.Handle);
		}
	}
	DeathWatches.Reset();
	Super::EndPlay(EndPlayReason);
}

bool UASMapStateComponent::GetDeathLocation(const APlayerState* PlayerState, FVector& OutLocation) const
{
	for (const FASDeathMarkerState& Marker : DeathMarkers)
	{
		if (Marker.PlayerState && Marker.PlayerState == PlayerState)
		{
			OutLocation = Marker.Location;
			return true;
		}
	}
	return false;
}

void UASMapStateComponent::RefreshDeathWatches()
{
	const AGameStateBase* GameState = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	// 떠난 플레이어와 ASC가 바뀐 플레이어의 구독을 정리한다.
	for (auto It = DeathWatches.CreateIterator(); It; ++It)
	{
		APlayerState* PlayerState = It.Key().Get();
		UAbilitySystemComponent* AbilitySystem = It.Value().AbilitySystem.Get();
		if (PlayerState && AbilitySystem && GameState->PlayerArray.Contains(PlayerState)
			&& ASMapAbilityUtils::FindAbilitySystemComponent(PlayerState) == AbilitySystem)
		{
			continue;
		}
		if (AbilitySystem)
		{
			AbilitySystem->RegisterGameplayTagEvent(ASGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
				.Remove(It.Value().Handle);
		}
		It.RemoveCurrent();
	}

	// 사망 태그는 PlayerState의 ASC에 있어서 폰이 사라져도 남는다.
	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		UAbilitySystemComponent* AbilitySystem = ASMapAbilityUtils::FindAbilitySystemComponent(PlayerState);
		if (!IsValid(PlayerState) || !IsValid(AbilitySystem) || DeathWatches.Contains(PlayerState))
		{
			continue;
		}
		FDeathWatch& Watch = DeathWatches.Add(PlayerState);
		Watch.AbilitySystem = AbilitySystem;
		Watch.Handle = AbilitySystem->RegisterGameplayTagEvent(ASGameplayTags::State_Dead, EGameplayTagEventType::NewOrRemoved)
			.AddUObject(this, &UASMapStateComponent::HandleDeadTagChanged, TWeakObjectPtr<APlayerState>(PlayerState));
		if (AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
		{
			SetDeathMarker(PlayerState, true);
		}
	}

	// 목록에서 빠진 플레이어의 마커를 지운다.
	const int32 Removed = DeathMarkers.RemoveAll([GameState](const FASDeathMarkerState& Marker)
	{
		return !Marker.PlayerState || !GameState->PlayerArray.Contains(Marker.PlayerState);
	});
	if (Removed > 0)
	{
		GetOwner()->ForceNetUpdate();
	}
}

void UASMapStateComponent::HandleDeadTagChanged(FGameplayTag Tag, int32 NewCount, TWeakObjectPtr<APlayerState> WeakPlayerState)
{
	if (APlayerState* PlayerState = WeakPlayerState.Get())
	{
		SetDeathMarker(PlayerState, NewCount > 0);
	}
}

void UASMapStateComponent::SetDeathMarker(APlayerState* PlayerState, bool bDead)
{
	const int32 Index = DeathMarkers.IndexOfByPredicate([PlayerState](const FASDeathMarkerState& Marker)
	{
		return Marker.PlayerState == PlayerState;
	});
	if (!bDead)
	{
		if (Index != INDEX_NONE)
		{
			DeathMarkers.RemoveAt(Index);
			GetOwner()->ForceNetUpdate();
		}
		return;
	}

	// 태그가 붙는 순간에는 아직 죽은 몸이 남아 있으므로 그 위치를 쓴다.
	const UAbilitySystemComponent* AbilitySystem = ASMapAbilityUtils::FindAbilitySystemComponent(PlayerState);
	const AActor* Body = AbilitySystem ? AbilitySystem->GetAvatarActor() : nullptr;
	if (!IsValid(Body) || Body == PlayerState)
	{
		Body = PlayerState->GetPawn();
	}
	if (Index != INDEX_NONE || !IsValid(Body))
	{
		return;
	}

	FASDeathMarkerState& Marker = DeathMarkers.AddDefaulted_GetRef();
	Marker.PlayerState = PlayerState;
	Marker.Location = Body->GetActorLocation();
	GetOwner()->ForceNetUpdate();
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

void UASMapStateComponent::OnRep_MapDefinition()
{
	if (MapDefinition && GetWorld())
	{
		if (UASMonsterAssetPreloadSubsystem* Preload = GetWorld()->GetSubsystem<UASMonsterAssetPreloadSubsystem>();
			Preload && Preload->StartForDefinition(*MapDefinition))
		{
			// Direct and late-joining clients can receive the definition without the loading-level read-ahead.
			Preload->FinishInitialPreload();
		}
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

	Pings = NewPings;
	GetOwner()->ForceNetUpdate();
}

void UASMapStateComponent::MulticastPingAdded_Implementation(const FASPingState& Ping)
{
	if (UASPingSubsystem* PingSubsystem = UASPingSubsystem::Get(this))
	{
		PingSubsystem->BroadcastAddedPing(Ping);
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
