#include "MapSystem/Zone/Effects/ASZoneStrikeSubsystem.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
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
	TMap<TWeakObjectPtr<APawn>, FCooldown> CurrentCooldowns;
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
				CurrentCooldowns.Add(Pawn, *Previous);
				if (!Pending.Contains(Pawn))
				{
					NextWakeTime = FMath::Min(NextWakeTime, Previous->NextMarkTime);
				}
				continue;
			}
			if (Pending.Contains(Pawn))
			{
				continue;
			}

			const FASZoneEventSettings* Entry = EffectDefinition->FindEvent(Event->EventId);
			if (!Entry || !Entry->Strike.bEnabled)
			{
				continue;
			}
			const FASZoneStrikeSettings& Settings = Entry->Strike;
			const double StrikeTime = ServerTime + Settings.StrikeDelaySeconds;
			if (AASZoneStrikeMarker* Marker = PlaceMarker(*Pawn, Settings, ServerTime, StrikeTime))
			{
				Pending.Add(Pawn, { Marker, ZoneId, StrikeTime });
				CurrentCooldowns.Add(Pawn, { *Event, ServerTime + Settings.MarkIntervalSeconds });
			}
		}
	}
	Cooldowns = MoveTemp(CurrentCooldowns);
	for (const auto& Pair : Pending)
	{
		NextWakeTime = FMath::Min(NextWakeTime, Pair.Value.StrikeTime);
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
	const UASMapStateComponent* State = MapState.Get();
	if (!State || State->GetSnapshot().MatchId != MatchId || !State->GetSnapshot().bMapRunning
		|| !State->GetSnapshot().bMapReady || !EffectDefinition.IsValid())
	{
		Reset();
		return;
	}

	TGuardValue<bool> ResolvingGuard(bResolving, true);
	RetiringMarkers.RemoveAll([](const auto& Marker) { return !Marker.IsValid(); });
	TArray<TWeakObjectPtr<APawn>, TInlineAllocator<4>> Due;
	for (const auto& Pair : Pending)
	{
		if (ServerTime >= Pair.Value.StrikeTime)
		{
			Due.Add(Pair.Key);
		}
	}
	for (const TWeakObjectPtr<APawn>& Key : Due)
	{
		// 피해 알림이 매치를 초기화해도 남은 표식을 다시 타격하지 않는다.
		FPendingStrike PendingStrike;
		if (Pending.RemoveAndCopyValue(Key, PendingStrike))
		{
			Strike(PendingStrike);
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
	ApplyStrikeDamage(Origin, Settings, PendingStrike.ZoneId);
	Marker->MulticastStrike();
}

void UASZoneStrikeSubsystem::ApplyStrikeDamage(const FVector& Origin, const FASZoneStrikeSettings& Settings, FName ZoneId)
{
	const FASZoneRuntimeState* Zone = MapState.IsValid() ? MapState->GetSnapshot().FindZone(ZoneId) : nullptr;
	const float Damage = Zone ? Settings.GetDamageForLevel(Zone->DangerLevel) : 0.0f;
	UASCombatTargetSubsystem* Combat = GetWorld()->GetSubsystem<UASCombatTargetSubsystem>();
	if (!Combat || Damage <= 0.0f)
	{
		return;
	}

	// 환경 피해에는 공격자의 ASC나 유물 보정을 사용하지 않는다.
	const FGameplayEffectContextHandle Context(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
	FGameplayEffectSpecHandle Spec(new FGameplayEffectSpec(Settings.DamageEffect.GetDefaultObject(), Context, 1.0f));
	Spec.Data->SetSetByCallerMagnitude(ASGameplayTags::Data_Damage, -Damage);
	Spec.Data->AddDynamicAssetTag(ASGameplayTags::Effect_Damage);

	FASCombatTargetQuery Query;
	Query.Shape = EASCombatTargetShape::Radius;
	Query.SearchOrigin = Origin;
	Query.SearchRadius = Settings.StrikeRadius;
	Query.Domain = EASCombatTargetDomain::All;
	Query.bCanHitPlayers = true;
	Query.bHitAllTeams = true;
	Query.bRequireAlive = true;
	Combat->ResolveAndApply(Query, MakeArrayView(&Spec, 1));
}

void UASZoneStrikeSubsystem::Reset()
{
	auto Markers = MoveTemp(RetiringMarkers);
	for (const auto& Pair : Pending)
	{
		Markers.Add(Pair.Value.Marker);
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
