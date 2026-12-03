#include "MapSystem/Zone/Effects/ASZoneStrikeSubsystem.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Core/Combat/ASCombatTargetSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GAS/ASAbilityTags.h"
#include "GameplayEffect.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MapSystem/Zone/Effects/ASZoneStrikeMarker.h"
#include "Skills/ASSkillTags.h"

bool UASZoneStrikeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASZoneStrikeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Mass 처리까지 끝난 프레임에서 액터와 엔티티를 함께 타격한다.
	FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UASZoneStrikeSubsystem::OnWorldPostActorTick);
}

void UASZoneStrikeSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);
	Reset();
	Super::Deinitialize();
}

void UASZoneStrikeSubsystem::Update(const UASZoneEffectDefinition& Definition, const UASMapStateComponent& State,
	TConstArrayView<FASZoneEventState> Events, double ServerTime)
{
	if (MapState.Get() != &State || MatchId != State.GetSnapshot().MatchId || EffectDefinition.Get() != &Definition)
	{
		Reset();
	}
	MatchId = State.GetSnapshot().MatchId;
	EffectDefinition = &Definition;
	MapState = &State;
	ActiveZones.Reset();
	for (const FASZoneEventState& Event : Events)
	{
		if (Event.StartServerTime <= ServerTime && ServerTime < Event.EndServerTime)
		{
			const FASZoneEventSettings* Settings = Definition.FindEvent(Event.EventId);
			if (Settings && Settings->Strike.bEnabled)
			{
				ActiveZones.Add(Event.ZoneId, Event);
			}
		}
	}
	if (!bResolving)
	{
		RefreshPlayers(ServerTime);
	}
}

void UASZoneStrikeSubsystem::RefreshPlayers(double ServerTime)
{
	NextWakeTime = TNumericLimits<double>::Max();
	// 구역에서 잠시 나가도 같은 이벤트의 표식 간격은 유지한다.
	for (auto It = Cooldowns.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value().NextMarkTime <= ServerTime)
		{
			It.RemoveCurrent();
		}
	}
	if (!ActiveZones.IsEmpty())
	{
		for (APawn* Pawn : TActorRange<APawn>(GetWorld()))
		{
			if (!IsValid(Pawn) || UASZoneEffectDefinition::GetTargetForPawn(Pawn) != EASZoneEffectTarget::Players)
			{
				continue;
			}
			const UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(Pawn);
			if (!ASC || ASC->GetAvatarActor() != Pawn || ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
				|| ASC->HasMatchingGameplayTag(ASGameplayTags::State_Downed))
			{
				continue;
			}
			const FName ZoneId = UASMapFunctionLibrary::FindZoneIdAtLocation(this, Pawn->GetActorLocation());
			const FASZoneEventState* Event = ActiveZones.Find(ZoneId);
			if (!Event || ServerTime >= Event->EndServerTime)
			{
				continue;
			}

			const FCooldown* Previous = Cooldowns.Find(Pawn);
			if (Previous && !Previous->CanMark(*Event, ServerTime))
			{
				NextWakeTime = FMath::Min(NextWakeTime, Previous->NextMarkTime);
				continue;
			}

			const FASZoneEventSettings* Entry = EffectDefinition->FindEvent(Event->EventId);
			if (!Entry || !Entry->Strike.bEnabled)
			{
				continue;
			}
			const FASZoneStrikeSettings& Settings = Entry->Strike;
			const UASMapStateComponent* State = MapState.Get();
			const FASZoneRuntimeState* Zone = State ? State->GetSnapshot().FindZone(ZoneId) : nullptr;
			const double NextMarkTime = ServerTime + Settings.GetMarkIntervalForLevel(Zone ? Zone->DangerLevel : INDEX_NONE);
			const double StrikeTime = ServerTime + Settings.StrikeDelaySeconds;
			if (AASZoneStrikeMarker* Marker = PlaceMarker(*Pawn, Settings, ServerTime, StrikeTime))
			{
				Pending.Add({ Marker, ZoneId, StrikeTime });
				Cooldowns.Add(Pawn, { *Event, NextMarkTime });
				NextWakeTime = FMath::Min(NextWakeTime, NextMarkTime);
			}
		}
	}
	for (const FPendingStrike& PendingStrike : Pending)
	{
		NextWakeTime = FMath::Min(NextWakeTime, PendingStrike.StrikeTime);
	}
}

AASZoneStrikeMarker* UASZoneStrikeSubsystem::PlaceMarker(const APawn& Pawn, const FASZoneStrikeSettings& Settings,
	double StartTime, double StrikeTime)
{
	const FVector Feet = Pawn.GetActorLocation() - FVector::UpVector * Pawn.GetSimpleCollisionHalfHeight();
	const FTransform Transform(Feet);
	AASZoneStrikeMarker* Marker = GetWorld()->SpawnActorDeferred<AASZoneStrikeMarker>(Settings.MarkerClass, Transform,
		nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Marker)
	{
		Marker->InitializeMarker(StartTime, StrikeTime, Settings);
		Marker->FinishSpawning(Transform);
	}
	return Marker;
}

void UASZoneStrikeSubsystem::OnWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaTime)
{
	if (World != GetWorld() || NextWakeTime == TNumericLimits<double>::Max())
	{
		return;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		const double ServerTime = GameState->GetServerWorldTimeSeconds();
		if (ServerTime >= NextWakeTime)
		{
			ProcessDue(ServerTime);
		}
	}
}

void UASZoneStrikeSubsystem::ProcessDue(double ServerTime)
{
	if (bResolving)
	{
		return;
	}

	const auto IsMatchReady = [this]()
	{
		const UASMapStateComponent* State = MapState.Get();
		return State && State->GetSnapshot().MatchId == MatchId && State->GetSnapshot().bMapRunning
			&& State->GetSnapshot().bMapReady && EffectDefinition.IsValid();
	};
	if (!IsMatchReady())
	{
		Reset();
		return;
	}

	TGuardValue<bool> ResolvingGuard(bResolving, true);
	RetiringMarkers.RemoveAll([](const auto& Marker) { return !Marker.IsValid(); });
	for (int32 Index = 0; Index < Pending.Num();)
	{
		if (Pending[Index].StrikeTime > ServerTime)
		{
			++Index;
			continue;
		}

		// 피해 알림이 매치를 초기화할 수 있으므로 현재 표식만 꺼내 먼저 타격한다.
		const FPendingStrike PendingStrike = Pending[Index];
		Pending.RemoveAt(Index, 1, EAllowShrinking::No);
		Strike(PendingStrike);
		if (!IsMatchReady())
		{
			Reset();
			return;
		}
	}
	RefreshPlayers(ServerTime);
}

void UASZoneStrikeSubsystem::Strike(const FPendingStrike& PendingStrike)
{
	AASZoneStrikeMarker* Marker = PendingStrike.Marker.Get();
	if (!Marker)
	{
		return;
	}

	const FVector Origin = Marker->GetActorLocation();
	const FASZoneStrikeSettings& Settings = Marker->GetStrikeSettings();
	RetiringMarkers.Add(Marker);
	// 리슨 서버에서는 멀티캐스트 연출이 바로 실행되므로 피해를 먼저 적용한다.
	const TArray<FVector_NetQuantize> PlayerHitLocations = ApplyStrikeDamage(Origin, Settings, PendingStrike.ZoneId);
	if (AASZoneStrikeMarker* LiveMarker = PendingStrike.Marker.Get(); LiveMarker && !LiveMarker->IsActorBeingDestroyed())
	{
		LiveMarker->MulticastStrike(PlayerHitLocations);
	}
}

TArray<FVector_NetQuantize> UASZoneStrikeSubsystem::ApplyStrikeDamage(
	const FVector& Origin, const FASZoneStrikeSettings& Settings, FName ZoneId)
{
	const FASZoneRuntimeState* Zone = MapState.IsValid() ? MapState->GetSnapshot().FindZone(ZoneId) : nullptr;
	const float Damage = Zone ? Settings.GetDamageForLevel(Zone->DangerLevel) : 0.0f;
	UASCombatTargetSubsystem* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	if (!Combat || Damage <= 0.0f)
	{
		return {};
	}

	// 환경 피해에는 공격자의 ASC나 유물 보정을 사용하지 않는다.
	const FGameplayEffectContextHandle Context(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
	FGameplayEffectSpecHandle Spec(new FGameplayEffectSpec(Settings.DamageEffect.GetDefaultObject(), Context, 1.0f));
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
	Spec.Data->AddDynamicAssetTag(ASGameplayTags::Effect_Damage);

	// 낙뢰에 맞은 몬스터만 공격자 없이 피해 숫자를 표시한다.
	FGameplayEffectSpecHandle MonsterSpec(new FGameplayEffectSpec(*Spec.Data.Get()));
	MonsterSpec.Data->AddDynamicAssetTag(ASCombatEvents::EnvironmentalDamageNumber);

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Radius;
	Query.SearchOrigin = Origin;
	Query.SearchRadius = Settings.StrikeRadius;
	Query.bCanHitPlayers = true;
	Query.bHitAllTeams = true;
	Query.bRequireAlive = true;

	// 마지막 플레이어가 쓰러지면 매치가 즉시 끝나므로 같은 낙뢰의 몬스터 피해를 먼저 적용한다.
	const bool bCollectPlayerHitLocations = !Settings.PlayerHitSound.IsNull() && Settings.PlayerHitVolume > 0.0f;
	TArray<APawn*> Players;
	for (AActor* Actor : Combat->FindActorTargets(Query))
	{
		APawn* Pawn = Cast<APawn>(Actor);
		if (Pawn && UASZoneEffectDefinition::GetTargetForPawn(Pawn) == EASZoneEffectTarget::Players)
		{
			Players.Add(Pawn);
		}
		else if (IsValid(Actor))
		{
			Combat->ApplyEffectSpecToActor(MonsterSpec, Actor, {});
		}
	}

	Query.Domain = EASCombatTargetDomain::MassOnly;
	// Mass는 피해 GE를 적용하지 않으므로 숫자 표시 요청을 피격 정보로 넘긴다.
	FASCombatImpactContext Impact;
	Impact.bEnvironmentalDamageNumber = true;
	Combat->ResolveAndApply(Query, MakeArrayView(&MonsterSpec, 1), Impact);

	TArray<FVector_NetQuantize> PlayerHitLocations;
	for (APawn* Player : Players)
	{
		if (IsValid(Player) && Combat->ApplyEffectSpecToActor(Spec, Player, {}) > 0 && bCollectPlayerHitLocations)
		{
			PlayerHitLocations.Emplace(Player->GetActorLocation());
		}
	}
	return PlayerHitLocations;
}

void UASZoneStrikeSubsystem::Reset()
{
	auto Markers = MoveTemp(RetiringMarkers);
	for (const FPendingStrike& PendingStrike : Pending)
	{
		Markers.Add(PendingStrike.Marker);
	}
	Pending.Reset();
	Cooldowns.Reset();
	ActiveZones.Reset();
	MapState.Reset();
	EffectDefinition.Reset();
	MatchId = INDEX_NONE;
	NextWakeTime = TNumericLimits<double>::Max();
	for (const auto& WeakMarker : Markers)
	{
		if (AASZoneStrikeMarker* Marker = WeakMarker.Get())
		{
			Marker->Destroy();
		}
	}
}
