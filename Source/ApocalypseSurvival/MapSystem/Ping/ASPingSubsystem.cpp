#include "MapSystem/Ping/ASPingSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "MapSystem/Ping/ASPingRelay.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "Math/Box2D.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "GAS/ASAbilityTags.h"
#endif

#define LOCTEXT_NAMESPACE "ASPing"

namespace
{
	bool IsPingExpired(const FASPingState& Ping, double Now)
	{
		return Now - Ping.StartServerTime >= ASPing::DurationSeconds;
	}
}

UASPingSubsystem* UASPingSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UASPingSubsystem>() : nullptr;
}

bool UASPingSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UASPingSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	if (InWorld.GetNetMode() == NM_Client)
	{
		return;
	}

	FGameModeEvents::OnGameModePostLoginEvent().AddUObject(this, &UASPingSubsystem::HandlePostLogin);
	FGameModeEvents::OnGameModeLogoutEvent().AddUObject(this, &UASPingSubsystem::HandleLogout);
	RefreshRelays();
	InWorld.GetTimerManager().SetTimer(RelayRefreshTimer, this, &UASPingSubsystem::RefreshRelays, 1.0f, true);
}

void UASPingSubsystem::Deinitialize()
{
	FGameModeEvents::OnGameModePostLoginEvent().RemoveAll(this);
	FGameModeEvents::OnGameModeLogoutEvent().RemoveAll(this);

	for (const auto& Entry : ServerPlayers)
	{
		if (APlayerController* Controller = Entry.Key.ResolveObjectPtr())
		{
			Controller->OnDestroyed.RemoveDynamic(this, &UASPingSubsystem::HandleControllerDestroyed);
		}
	}
	ServerPlayers.Reset();
	LocalRelay.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RelayRefreshTimer);
		World->GetTimerManager().ClearTimer(ExpiryTimer);
	}

	Super::Deinitialize();
}

void UASPingSubsystem::HandlePostLogin(AGameModeBase* GameMode, APlayerController* Controller)
{
	if (GameMode->GetWorld() == GetWorld())
	{
		SpawnRelay(Controller);
	}
}

void UASPingSubsystem::HandleLogout(AGameModeBase* GameMode, AController* Controller)
{
	if (GameMode->GetWorld() == GetWorld())
	{
		RemoveRelay(Cast<APlayerController>(Controller));
	}
}

void UASPingSubsystem::HandleControllerDestroyed(AActor* Actor)
{
	RemoveRelay(Cast<APlayerController>(Actor));
}

void UASPingSubsystem::RefreshRelays()
{
	UWorld* World = GetWorld();
	// 심리스 트래블로 PostLogin을 건너뛰거나 중계 액터가 사라진 플레이어를 복구한다.
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		SpawnRelay(It->Get());
	}

	for (auto It = ServerPlayers.CreateIterator(); It; ++It)
	{
		APlayerController* Controller = It.Key().ResolveObjectPtr();
		AASPingRelay* Relay = It.Value().Relay.Get();
		if (Controller && Controller->GetWorld() == World && Relay)
		{
			continue;
		}

		It.RemoveCurrent();
		if (Controller)
		{
			Controller->OnDestroyed.RemoveDynamic(this, &UASPingSubsystem::HandleControllerDestroyed);
		}
		if (Relay && Relay->GetWorld() == World)
		{
			Relay->Destroy();
		}
	}
}

void UASPingSubsystem::SpawnRelay(APlayerController* Controller)
{
	// 중계 액터는 서버만 만든다. 클라이언트는 서버가 복제한 자기 중계 액터를 쓴다.
	UWorld* World = GetWorld();
	if (!IsValid(Controller) || Controller->GetWorld() != World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const FServerPlayer* Existing = ServerPlayers.Find(Controller);
	if ((Existing && Existing->Relay.IsValid()) || !UASMapFunctionLibrary::GetMapStateComponent(this)
		|| !UASMapFunctionLibrary::LevelHasMapZones(this))
	{
		return;
	}

	AASPingRelay* Relay = nullptr;
	for (TActorIterator<AASPingRelay> It(World); It; ++It)
	{
		if (It->GetOwner() == Controller)
		{
			Relay = *It;
			break;
		}
	}
	if (!Relay)
	{
		FActorSpawnParameters Params;
		Params.Owner = Controller;
		Relay = World->SpawnActor<AASPingRelay>(AASPingRelay::StaticClass(), Params);
	}
	if (Relay)
	{
		ServerPlayers.FindOrAdd(Controller).Relay = Relay;
		Controller->OnDestroyed.AddUniqueDynamic(this, &UASPingSubsystem::HandleControllerDestroyed);
	}
}

void UASPingSubsystem::RemoveRelay(APlayerController* Controller)
{
	FServerPlayer Player;
	if (Controller && ServerPlayers.RemoveAndCopyValue(Controller, Player))
	{
		Controller->OnDestroyed.RemoveDynamic(this, &UASPingSubsystem::HandleControllerDestroyed);
		if (AASPingRelay* Relay = Player.Relay.Get())
		{
			Relay->Destroy();
		}
	}
}

AASPingRelay* UASPingSubsystem::FindLocalRelay(const APlayerController* Controller)
{
	if (AASPingRelay* Relay = LocalRelay.Get(); Relay && Relay->GetOwner() == Controller)
	{
		return Relay;
	}

	LocalRelay.Reset();
	for (TActorIterator<AASPingRelay> It(GetWorld()); It; ++It)
	{
		if (It->GetOwner() == Controller)
		{
			LocalRelay = *It;
			return *It;
		}
	}
	return nullptr;
}

bool UASPingSubsystem::RequestPing(EASPingType Type, const FVector& WorldLocation)
{
	return RequestPingForPlayer(UGameplayStatics::GetPlayerController(this, 0), Type, WorldLocation);
}

bool UASPingSubsystem::RequestPingForPlayer(APlayerController* Controller, EASPingType Type, const FVector& WorldLocation, bool bTeleport)
{
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	if (!MapState || !MapState->GetSnapshot().bMapRunning || !MapState->GetMapDefinition()
		|| WorldLocation.ContainsNaN())
	{
		return false;
	}

	if (!Controller || !Controller->IsLocalController() || ASMapAbilityUtils::HasJammedTag(Controller->GetPawn()))
	{
		return false;
	}

	AASPingRelay* Relay = FindLocalRelay(Controller);
	if (!Relay)
	{
		return false;
	}

	if (Controller->HasAuthority())
	{
		HandleServerRequest(Controller, Type, WorldLocation, bTeleport);
	}
#if !UE_BUILD_SHIPPING
	else if (bTeleport)
	{
		Relay->ServerRequestPingTeleport(Type, FVector_NetQuantize(WorldLocation));
	}
#endif
	else
	{
		Relay->ServerRequestPing(Type, FVector_NetQuantize(WorldLocation));
	}
	return true;
}

void UASPingSubsystem::HandleServerRequest(APlayerController* Controller, EASPingType Type, const FVector& Location, bool bTeleport)
{
	if (!IsValid(Controller) || !Controller->HasAuthority()
		|| Type > EASPingType::Enemy || Location.ContainsNaN() || LastPingId == MAX_int32)
	{
		return;
	}

	FServerPlayer* Player = ServerPlayers.Find(Controller);
	APlayerState* PlayerState = Controller->GetPlayerState<APlayerState>();
	UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UASMapDefinition* Definition = MapState ? MapState->GetMapDefinition() : nullptr;
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	if (!Player || !IsValid(PlayerState) || !GameState || !Definition || !MapState->GetSnapshot().bMapRunning)
	{
		return;
	}

	if (ASMapAbilityUtils::HasJammedTag(Controller->GetPawn()))
	{
		UE_LOG(LogApocalypseSurvival, Verbose, TEXT("Ping request blocked by jamming for player %d."), PlayerState->GetPlayerId());
		return;
	}

	// 네트워크 좌표 반올림으로 넘을 수 있는 1cm를 허용하고 XY를 맵 경계에 맞춘다.
	constexpr double NetBoundsTolerance = 1.0;
	const FBox2D Bounds(Definition->MapWorldMin, Definition->MapWorldMax);
	const FVector2D XY(Location.X, Location.Y);
	if (!Bounds.ExpandBy(NetBoundsTolerance).IsInsideOrOn(XY))
	{
		return;
	}

	const double Now = GameState->GetServerWorldTimeSeconds();
	Player->AcceptedTimes.RemoveAll([Now](double Time) { return Now - Time >= ASPing::RateWindowSeconds; });
	if (Player->AcceptedTimes.Num() >= ASPing::MaxPerWindow)
	{
		UE_LOG(LogApocalypseSurvival, Verbose, TEXT("Ping request rate limit reached for player %d."), PlayerState->GetPlayerId());
		return;
	}
	Player->AcceptedTimes.Add(Now);

	TArray<FASPingState> Pings = MapState->GetPings();
	Pings.RemoveAll([Now](const FASPingState& Ping) { return IsPingExpired(Ping, Now); });

	// 목록의 순서는 서버 발급 순서이므로 첫 번째 소유 핑이 가장 오래됐다.
	int32 Oldest = INDEX_NONE;
	int32 ActiveCount = 0;
	for (int32 Index = 0; Index < Pings.Num(); ++Index)
	{
		if (Pings[Index].Owner == PlayerState)
		{
			if (Oldest == INDEX_NONE)
			{
				Oldest = Index;
			}
			++ActiveCount;
		}
	}
	if (ActiveCount >= ASPing::MaxActivePerPlayer)
	{
		Pings.RemoveAt(Oldest);
	}

	FASPingState& Ping = Pings.AddDefaulted_GetRef();
	Ping.PingId = ++LastPingId;
	Ping.Type = Type;
	Ping.Location = FVector(Bounds.GetClosestPointTo(XY), Location.Z);
	Ping.Owner = PlayerState;
	Ping.StartServerTime = Now;

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (!Timers.IsTimerActive(ExpiryTimer))
	{
		Timers.SetTimer(ExpiryTimer, this, &UASPingSubsystem::RemoveExpiredPings, 0.5f, true);
	}
	MapState->ServerWritePings(Pings);

#if !UE_BUILD_SHIPPING
	if (bTeleport && IsValid(Controller))
	{
		APawn* Pawn = Controller->GetPawn();
		const UCapsuleComponent* Capsule = IsValid(Pawn) ? Pawn->FindComponentByClass<UCapsuleComponent>() : nullptr;
		const UAbilitySystemComponent* Abilities = ASMapAbilityUtils::FindAbilitySystemComponent(Pawn);
		if (Capsule && Abilities && !Abilities->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
		{
			// 서버가 경계 안으로 보정한 핑 좌표를 캡슐 중심 높이로 올린다.
			const FVector Destination = Ping.Location + FVector(0.0, 0.0, Capsule->GetScaledCapsuleHalfHeight());
			Pawn->TeleportTo(Destination, Pawn->GetActorRotation());
		}
	}
#endif
}

void UASPingSubsystem::RemoveExpiredPings()
{
	UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const AGameStateBase* GameState = GetWorld()->GetGameState();
	if (MapState && GameState)
	{
		const double Now = GameState->GetServerWorldTimeSeconds();
		TArray<FASPingState> Pings = MapState->GetPings();
		Pings.RemoveAll([Now](const FASPingState& Ping) { return IsPingExpired(Ping, Now); });
		MapState->ServerWritePings(Pings);
		if (!Pings.IsEmpty())
		{
			return;
		}
	}
	GetWorld()->GetTimerManager().ClearTimer(ExpiryTimer);
}

void UASPingSubsystem::ResetServerMatch()
{
	GetWorld()->GetTimerManager().ClearTimer(ExpiryTimer);
	for (auto& Entry : ServerPlayers)
	{
		Entry.Value.AcceptedTimes.Reset();
	}
}

TArray<FASPingState> UASPingSubsystem::GetActivePings() const
{
	const UASMapStateComponent* MapState = UASMapFunctionLibrary::GetMapStateComponent(this);
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!MapState || !MapState->GetSnapshot().bMapRunning || !GameState)
	{
		return {};
	}

	const double Now = GameState->GetServerWorldTimeSeconds();
	return MapState->GetPings().FilterByPredicate([Now](const FASPingState& Ping) { return !IsPingExpired(Ping, Now); });
}

float UASPingSubsystem::GetPingAge(const UObject* WorldContext, const FASPingState& Ping)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	return GameState ? static_cast<float>(FMath::Max(0.0, GameState->GetServerWorldTimeSeconds() - Ping.StartServerTime)) : 0.0f;
}

void UASPingSubsystem::BroadcastAddedPings(const TArray<FASPingState>& OldPings, const TArray<FASPingState>& NewPings)
{
	if (!OnPingAdded.IsBound())
	{
		return;
	}

	// 알림 중 요청이 다시 들어와도 복제 배열을 순회하는 도중에 바뀌지 않도록 복사한다.
	const TArray<FASPingState> AddedPings = NewPings.FilterByPredicate([&OldPings](const FASPingState& Ping)
	{
		return !OldPings.ContainsByPredicate([&Ping](const FASPingState& Old) { return Old.PingId == Ping.PingId; });
	});
	for (const FASPingState& Ping : AddedPings)
	{
		OnPingAdded.Broadcast(Ping);
	}
}

FLinearColor UASPingSubsystem::GetTypeColor(EASPingType Type)
{
	switch (Type)
	{
	case EASPingType::Danger: return FLinearColor::Red;
	case EASPingType::OnMyWay: return FLinearColor(0.25f, 0.6f, 1.0f);
	case EASPingType::Help: return FLinearColor::Yellow;
	case EASPingType::Enemy: return FLinearColor(1.0f, 0.35f, 0.0f);
	default: return FLinearColor::White;
	}
}

FText UASPingSubsystem::GetTypeLabel(EASPingType Type)
{
	switch (Type)
	{
	case EASPingType::Danger: return LOCTEXT("Danger", "위험");
	case EASPingType::OnMyWay: return LOCTEXT("OnMyWay", "가는 중");
	case EASPingType::Help: return LOCTEXT("Help", "도움 요청");
	case EASPingType::Enemy: return LOCTEXT("Enemy", "적 발견");
	default: return LOCTEXT("Default", "여기");
	}
}

FLinearColor UASPingSubsystem::GetPlayerColor(const APlayerState* PlayerState)
{
	if (!PlayerState)
	{
		return FLinearColor::White;
	}

	// 미니맵의 공통 아군색을 포함하고, 핑은 PlayerId로 플레이어별 색을 구분한다.
	static const FLinearColor Palette[] =
	{
		FLinearColor(0.2f, 0.8f, 1.0f),
		FLinearColor(0.35f, 1.0f, 0.55f),
		FLinearColor(0.9f, 0.55f, 1.0f),
		FLinearColor(1.0f, 0.65f, 0.3f)
	};
	const auto Index = static_cast<uint32>(PlayerState->GetPlayerId()) % UE_ARRAY_COUNT(Palette);
	return Palette[Index];
}

#undef LOCTEXT_NAMESPACE
