#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AbilitySystemComponent.h"
#include "ApocalypseSurvival.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GAS/ASAbilityTags.h"
#include "GameplayEffect.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Vision/ASVisionAttributeSet.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MapSystem/Zone/Effects/ASZoneStrikeSubsystem.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"
#include "TimerManager.h"

namespace ASZoneEffectComponentPrivate
{
	constexpr double ZoneEventPhaseMarginSeconds = 10.0;

	bool HasRadiationGain(const FASZoneEffectGroup& Group)
	{
		return Group.ContainsByPredicate([](const FASZoneEffectRow* Row)
		{
			return Row->DataTag == ASZoneEffectTags::RadiationGainTag;
		});
	}

	const FGameplayTag& GetZoneEffectTag()
	{
		static const FGameplayTag ZoneEffectTag = FGameplayTag::RequestGameplayTag(TEXT("Effect.Zone"));
		return ZoneEffectTag;
	}
}

UASZoneEffectComponent::UASZoneEffectComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UASZoneEffectComponent::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (!UASMapFunctionLibrary::LevelHasMapZones(this))
	{
		return;
	}

	const UASMapGameFlowComponent* MapFlow = GetOwner()->FindComponentByClass<UASMapGameFlowComponent>();
	const UASMapDefinition* MapDefinition = MapFlow ? MapFlow->GetMapDefinition() : nullptr;
	ZoneEffectDefinition = MapDefinition ? MapDefinition->ZoneEffectDefinition.Get() : nullptr;

	if (!IsValid(ZoneEffectDefinition))
	{
		// 비워 둔 것은 의도된 설정이므로 오류가 아니다.
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("Zone effects disabled: the map definition has no ZoneEffectDefinition."));
		return;
	}
	TArray<FString> Errors;
	// 화면 값은 클라이언트에서 0~1로 잘라 쓰므로 서버 시작 검증에서 뺀다.
	if (!ZoneEffectDefinition->ValidateDefinition(Errors, false))
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Zone effects disabled: %s"), *FString::Join(Errors, TEXT("; ")));
		return;
	}

	bUsesRadiation = ZoneEffectDefinition->UsesRadiation();
	bRunning = true;
	World->GetTimerManager().SetTimer(UpdateTimer, this, &UASZoneEffectComponent::UpdateEffects,
		ZoneEffectDefinition->UpdateInterval, true);
	// 이미 준비된 맵도 즉시 처리하고, 이후의 스냅샷 변경을 구독한다.
	UpdateEffects();
}

void UASZoneEffectComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bRunning = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(UpdateTimer);
	}
	BindMapState(nullptr);
	RemoveAllEffects();
	Super::EndPlay(EndPlayReason);
}

void UASZoneEffectComponent::BindMapState(UASMapStateComponent* NewMapState)
{
	if (MapState.Get() == NewMapState)
	{
		return;
	}
	ResetZoneEvents();
	if (UASMapStateComponent* OldMapState = MapState.Get())
	{
		OldMapState->OnMapStateUpdated.RemoveDynamic(this, &UASZoneEffectComponent::HandleMapStateUpdated);
		OldMapState->OnMatchReset.RemoveDynamic(this, &UASZoneEffectComponent::HandleMatchReset);
	}
	MapState = NewMapState;
	if (NewMapState)
	{
		NewMapState->OnMapStateUpdated.AddDynamic(this, &UASZoneEffectComponent::HandleMapStateUpdated);
		NewMapState->OnMatchReset.AddDynamic(this, &UASZoneEffectComponent::HandleMatchReset);
	}
}

void UASZoneEffectComponent::UpdateEffects()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASZoneEffect_Update);
	UWorld* World = GetWorld();
	if (!bRunning || bUpdating || !World || World->GetNetMode() == NM_Client || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	// GAS의 적용/제거 알림에서 맵 이벤트가 발생해도 순회에 재진입하지 않는다.
	TGuardValue<bool> UpdatingGuard(bUpdating, true);
	UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	BindMapState(State);
	const AGameStateBase* WorldState = World->GetGameState();
	const AASGameState* GameState = Cast<AASGameState>(WorldState);
	const EGamePhase Phase = GameState ? GameState->GetCurrentPhase() : EGamePhase::Ready;
	if (!State || !WorldState || !State->GetSnapshot().bMapReady || !State->GetSnapshot().bMapRunning
		|| !IsValid(ZoneEffectDefinition) || (GameState && Phase != EGamePhase::Day && Phase != EGamePhase::Night))
	{
		RemoveAllEffects();
		return;
	}
	WarnUnknownZoneRows();
	const double ServerTime = WorldState->GetServerWorldTimeSeconds();
	if (GameState)
	{
		UpdateZoneEvents(*State, *GameState, ServerTime);
		if (UASZoneStrikeSubsystem* Strikes = World->GetSubsystem<UASZoneStrikeSubsystem>())
		{
			Strikes->Update(*ZoneEffectDefinition, *State, ZoneEvents, ServerTime);
		}
	}

	// PlayerState의 ASC가 새 몸을 가리키기 전에 붙었던 효과를 먼저 제거한다.
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		UAbilitySystemComponent* ASC = It.Key().Get();
		APawn* Pawn = It.Value().Pawn.Get();
		if (!ASC || !Pawn || ASC->GetAvatarActor() != Pawn
			|| ASMapAbilityUtils::FindAbilitySystemComponent(Pawn) != ASC)
		{
			FEntry Entry = MoveTemp(It.Value());
			It.RemoveCurrent();
			ReleaseEntry(ASC, Entry);
		}
	}

	struct FRadiationUpdate
	{
		TWeakObjectPtr<APawn> Pawn;
		bool bGaining = false;
	};

	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FRadiationUpdate> RadiationPlayers;
	TSet<TWeakObjectPtr<UAbilitySystemComponent>> Seen;
	TArray<FASZoneEventStatus> EventStatuses;
	for (APawn* Pawn : TActorRange<APawn>(World))
	{
		if (!IsValid(Pawn))
		{
			continue;
		}
		UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(Pawn);
		// 이전 몸도 같은 ASC를 반환할 수 있으므로 새 아바타의 항목을 건드리지 않는다.
		if (!IsValid(ASC) || ASC->GetAvatarActor() != Pawn)
		{
			continue;
		}
		Seen.Add(ASC);
		// 구역 효과가 시야 배율을 바꿀 수 있게 시야 소스가 있는 폰의 ASC에 시야 능력치를 붙인다. 효과보다 먼저 있어야 modifier가 걸린다.
		if (!ASC->GetSet<UASVisionAttributeSet>() && Pawn->FindComponentByClass<UASVisionSourceComponent>())
		{
			ASC->AddSpawnedAttribute(NewObject<UASVisionAttributeSet>(ASC->GetOwner()));
			// 세트가 없을 때 건너뛴 시야 modifier가 적용되도록 슬롯을 다시 만든다.
			RemoveEntry(ASC);
		}
		const EASZoneEffectTarget Target = UASZoneEffectDefinition::GetTargetForPawn(Pawn);
		FRadiationUpdate* RadiationUpdate = nullptr;
		if (Target == EASZoneEffectTarget::Players)
		{
			if (bUsesRadiation)
			{
				EnsureRadiationAttributeSet(ASC);
			}
			if (ASC->GetSet<UASRadiationAttributeSet>())
			{
				RadiationUpdate = &RadiationPlayers.Add(ASC, { Pawn, false });
			}
		}

		const FName ZoneId = UASMapFunctionLibrary::FindZoneIdAtLocation(this, Pawn->GetActorLocation());
		const FASZoneRuntimeState* Zone = ZoneId.IsNone() ? nullptr : State->GetSnapshot().FindZone(ZoneId);
		if (!Zone || Zone->DangerLevel < ASMap::MinDangerLevel || Zone->DangerLevel > ASMap::MaxDangerLevel
			|| ASC->HasAnyMatchingGameplayTags(ZoneEffectDefinition->BlockedTags))
		{
			RemoveEntry(ASC);
			continue;
		}

		const int32 DangerLevel = Zone->DangerLevel;
		FASZoneEffectContext Context;
		Context.Phase = Phase;
		State->GetZoneEventStates(ZoneId, ServerTime, EventStatuses);
		for (const FASZoneEventStatus& Status : EventStatuses)
		{
			if (Status.bActive)
			{
				Context.ActiveEvents.Add(Status.EventId);
			}
		}

		TArray<FASZoneEffectGroup> Groups;
		TArray<FASZoneEffectGroup> ZoneGroups;
		ZoneEffectDefinition->FindRows(NAME_None, Target, Groups);
		ZoneEffectDefinition->FindRows(ZoneId, Target, ZoneGroups);
		Groups.Append(MoveTemp(ZoneGroups));
		const bool bDead = RadiationUpdate && ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead);
		Groups.RemoveAll([&Context, bDead](const FASZoneEffectGroup& Group)
		{
			const FASZoneEffectRow& Row = *Group[0];
			return !Row.MatchesConditions(Context) || (bDead && ASZoneEffectComponentPrivate::HasRadiationGain(Group));
		});

		TSet<FEffectSlotKey> DesiredSlots;
		for (const FASZoneEffectGroup& Group : Groups)
		{
			DesiredSlots.Add({ Group[0]->ZoneId, Group[0]->Effect });
		}
		FEntry& Entry = Entries.FindOrAdd(ASC);
		Entry.Pawn = Pawn;
		for (auto SlotIt = Entry.Slots.CreateIterator(); SlotIt; ++SlotIt)
		{
			if (!DesiredSlots.Contains(SlotIt.Key()))
			{
				RemoveSlot(ASC, SlotIt.Value());
				SlotIt.RemoveCurrent();
			}
		}

		// 키와 대상, 위험도가 같은 기본 효과는 구역을 이동해도 유지한다.
		for (const FASZoneEffectGroup& Group : Groups)
		{
			const FEffectSlotKey Key{ Group[0]->ZoneId, Group[0]->Effect };
			FEffectSlot& Slot = Entry.Slots.FindOrAdd(Key);
			SyncSlot(ASC, Slot, Group, DangerLevel);
			if (!Slot.Handle.IsValid())
			{
				Entry.Slots.Remove(Key);
			}
			else if (RadiationUpdate && !RadiationUpdate->bGaining && ASZoneEffectComponentPrivate::HasRadiationGain(Group)
				&& ASC->GetActiveGameplayEffect(Slot.Handle))
			{
				RadiationUpdate->bGaining = true;
			}
		}
		if (Entry.Slots.IsEmpty())
		{
			Entries.Remove(ASC);
		}
	}

	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (!Seen.Contains(It.Key()))
		{
			UAbilitySystemComponent* ASC = It.Key().Get();
			FEntry Entry = MoveTemp(It.Value());
			It.RemoveCurrent();
			ReleaseEntry(ASC, Entry);
		}
	}

	// 구역 밖에서도 방사능을 추적하되 ASC를 공유하는 새 몸에 이전 상태를 넘기지 않는다.
	for (auto It = RadiationStates.CreateIterator(); It; ++It)
	{
		UAbilitySystemComponent* ASC = It.Key().Get();
		const APawn* Pawn = It.Value().Pawn.Get();
		const FRadiationUpdate* RadiationUpdate = RadiationPlayers.Find(It.Key());
		if (!ASC || !Pawn || !RadiationUpdate || RadiationUpdate->Pawn.Get() != Pawn || ASC->GetAvatarActor() != Pawn)
		{
			FRadiationState RadiationState = It.Value();
			It.RemoveCurrent();
			ResetRadiation(ASC, RadiationState);
		}
	}

	const float Elapsed = LastRadiationUpdateTime.IsSet()
		? static_cast<float>(FMath::Clamp(ServerTime - LastRadiationUpdateTime.GetValue(), 0.0, 1.0)) : 0.0f;
	LastRadiationUpdateTime = ServerTime;
	for (const auto& Pair : RadiationPlayers)
	{
		UAbilitySystemComponent* ASC = Pair.Key.Get();
		const APawn* Pawn = Pair.Value.Pawn.Get();
		if (ASC && Pawn && ASC->GetAvatarActor() == Pawn && ASC->GetSet<UASRadiationAttributeSet>())
		{
			FRadiationState& RadiationState = RadiationStates.FindOrAdd(Pair.Key);
			RadiationState.Pawn = Pawn;
			UpdateRadiation(ASC, RadiationState, Pair.Value.bGaining, Elapsed);
		}
	}
}

void UASZoneEffectComponent::EnsureRadiationAttributeSet(UAbilitySystemComponent* ASC)
{
	if (!ASC->GetSet<UASRadiationAttributeSet>())
	{
		ASC->AddSpawnedAttribute(NewObject<UASRadiationAttributeSet>(ASC->GetOwner()));
		// 세트가 없을 때 건너뛴 modifier가 적용되도록 슬롯을 다시 만든다.
		RemoveEntry(ASC);
	}
}

void UASZoneEffectComponent::UpdateRadiation(UAbilitySystemComponent* ASC, FRadiationState& RadiationState,
	bool bGaining, float Elapsed)
{
	if (ASC->HasMatchingGameplayTag(ASGameplayTags::State_Dead)
		|| ASC->HasAnyMatchingGameplayTags(ZoneEffectDefinition->BlockedTags))
	{
		ResetRadiation(ASC, RadiationState);
		return;
	}

	const FASZoneRadiationSettings& Settings = ZoneEffectDefinition->Radiation;
	const FGameplayAttribute Attribute = UASRadiationAttributeSet::GetRadiationAttribute();
	float Value = ASC->GetNumericAttributeBase(Attribute);
	// 피폭 기준에 닿은 틱에 구역을 벗어나도 피폭이 시작된다.
	const bool bReachedExposure = Value >= UASRadiationAttributeSet::ExposureRadiation;
	if (!bGaining && Value > 0.0f)
	{
		const float Decayed = FMath::Max(0.0f, Value - Settings.DecayPerSecond * Elapsed);
		if (Decayed != Value)
		{
			Value = Decayed;
			ASC->SetNumericAttributeBase(Attribute, Value);
		}
	}

	if (Value <= KINDA_SMALL_NUMBER)
	{
		RemoveRadiationDamage(ASC, RadiationState);
		return;
	}

	const float DamageMagnitude = -Settings.GetDamagePerTick(Value);
	if (ASC->GetActiveGameplayEffect(RadiationState.DamageHandle))
	{
		if (DamageMagnitude != RadiationState.LastDamageMagnitude)
		{
			// 반올림한 피해가 0이어도 피폭은 유지하고, 피해 주기를 건드리지 않고 수치만 바꾼다.
			ASC->UpdateActiveGameplayEffectSetByCallerMagnitude(RadiationState.DamageHandle,
				ASZoneEffectTags::RadiationDamageTag, DamageMagnitude);
			RadiationState.LastDamageMagnitude = DamageMagnitude;
		}
	}
	else if (bReachedExposure && Settings.DamageEffect)
	{
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Settings.DamageEffect, 1.0f, ASC->MakeEffectContext());
		if (Spec.IsValid())
		{
			Spec.Data->SetSetByCallerMagnitude(ASZoneEffectTags::RadiationDamageTag, DamageMagnitude);
			Spec.Data->AddDynamicAssetTag(ASZoneEffectComponentPrivate::GetZoneEffectTag());
			RadiationState.DamageHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			RadiationState.LastDamageMagnitude = DamageMagnitude;
		}
	}
}

void UASZoneEffectComponent::RemoveRadiationDamage(UAbilitySystemComponent* ASC, FRadiationState& RadiationState)
{
	const FActiveGameplayEffectHandle Handle = RadiationState.DamageHandle;
	RadiationState.DamageHandle.Invalidate();
	RadiationState.LastDamageMagnitude = 0.0f;
	if (IsValid(ASC) && Handle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(Handle);
	}
}

void UASZoneEffectComponent::ResetRadiation(UAbilitySystemComponent* ASC, FRadiationState& RadiationState)
{
	if (IsValid(ASC) && ASC->GetSet<UASRadiationAttributeSet>())
	{
		const FGameplayAttribute Attribute = UASRadiationAttributeSet::GetRadiationAttribute();
		if (ASC->GetNumericAttributeBase(Attribute) != 0.0f)
		{
			ASC->SetNumericAttributeBase(Attribute, 0.0f);
		}
	}
	RemoveRadiationDamage(ASC, RadiationState);
}

void UASZoneEffectComponent::WarnUnknownZoneRows()
{
	if (bCheckedZoneRows)
	{
		return;
	}
	const UASMapWorldSubsystem* Subsystem = UASMapWorldSubsystem::Get(this);
	if (!Subsystem)
	{
		return;
	}
	// 맵이 준비되고 실행된 후 최초 한 번만 검사한다. 매치 초기화로 경고를 반복하지 않는다.
	bCheckedZoneRows = true;
	for (const FASZoneEventSettings& Event : ZoneEffectDefinition->Events)
	{
		TArray<FString> UnknownZones;
		for (FName ZoneId : Event.ZoneIds)
		{
			if (!Subsystem->FindZone(ZoneId))
			{
				UnknownZones.AddUnique(ZoneId.ToString());
			}
		}
		if (!UnknownZones.IsEmpty())
		{
			UnknownZones.Sort();
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: Events[%s].ZoneIds has no zone in the level: %s"),
				*Event.EventId.ToString(), *FString::Join(UnknownZones, TEXT(", ")));
		}
	}

	const UDataTable* Table = ZoneEffectDefinition->ZoneEffectTable;
	if (!IsValid(Table) || Table->GetRowStruct() != FASZoneEffectRow::StaticStruct())
	{
		return;
	}

	TArray<FString> UnknownRows;
	for (const auto& Pair : Table->GetRowMap())
	{
		const FASZoneEffectRow* Row = reinterpret_cast<const FASZoneEffectRow*>(Pair.Value);
		if (Row && !Row->ZoneId.IsNone() && !Subsystem->FindZone(Row->ZoneId))
		{
			UnknownRows.Add(FString::Printf(TEXT("%s (ZoneId=%s)"), *Pair.Key.ToString(), *Row->ZoneId.ToString()));
		}
	}
	if (!UnknownRows.IsEmpty())
	{
		UnknownRows.Sort();
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: ZoneEffectTable '%s' has rows with no zone in the level: %s"),
			*Table->GetName(), *FString::Join(UnknownRows, TEXT(", ")));
	}
}

bool UASZoneEffectComponent::CanRunZoneEvents(const AASGameState& GameState) const
{
	const EGamePhase Phase = GameState.GetCurrentPhase();
	if (Phase == EGamePhase::Day)
	{
		return true;
	}
	const AASGameMode* GameMode = Cast<AASGameMode>(GetOwner());
	return Phase == EGamePhase::Night && (!GameMode || !GameMode->IsBossDay(GameState.GetCurrentDay()));
}

void UASZoneEffectComponent::UpdateZoneEvents(UASMapStateComponent& State, const AASGameState& GameState, double ServerTime)
{
	using ASZoneEffectComponentPrivate::ZoneEventPhaseMarginSeconds;
	const FASMapStateSnapshot& Snapshot = State.GetSnapshot();
	const bool bNewMatch = ZoneEventMatchId != Snapshot.MatchId;
	if (bNewMatch)
	{
		ZoneEventMatchId = Snapshot.MatchId;
		const UASMapGameFlowComponent* MapFlow = GetOwner()->FindComponentByClass<UASMapGameFlowComponent>();
		ZoneEventRandom.Initialize(MapFlow ? MapFlow->GetMatchSeed() : Snapshot.MatchId);
	}

	const EGamePhase Phase = GameState.GetCurrentPhase();
	const int32 Day = GameState.GetCurrentDay();
	const double PhaseStart = GameState.GetPhaseStartServerTime();
	const bool bNewPhase = bNewMatch || ZoneEventPhase != Phase || ZoneEventDay != Day || ZoneEventPhaseStart != PhaseStart;
	bool bChanged = false;
	if (bNewPhase)
	{
		ZoneEventPhase = Phase;
		ZoneEventDay = Day;
		ZoneEventPhaseStart = PhaseStart;
		bZoneEventSlotUsed = false;
		bChanged = !ZoneEvents.IsEmpty();
		ZoneEvents.Reset();
		if (UASZoneStrikeSubsystem* Strikes = UWorld::GetSubsystem<UASZoneStrikeSubsystem>(GetWorld()))
		{
			Strikes->Reset();
		}
	}
	else
	{
		bChanged = ZoneEvents.RemoveAll([ServerTime](const FASZoneEventState& Event)
		{
			return Event.EndServerTime <= ServerTime;
		}) > 0;
	}

	if (!bZoneEventSlotUsed && GameState.HasPhaseTimeLimit() && CanRunZoneEvents(GameState))
	{
		bZoneEventSlotUsed = true;
		const double EarliestWarning = FMath::Max(ServerTime, PhaseStart + ZoneEventPhaseMarginSeconds);
		const double LatestEnd = GameState.GetPhaseEndServerTime() - ZoneEventPhaseMarginSeconds;
		TArray<const FASZoneEventSettings*> Candidates;
		for (const FASZoneRuntimeState& Zone : Snapshot.Zones)
		{
			if (Zone.ZoneId.IsNone())
			{
				continue;
			}
			Candidates.Reset();
			for (const FASZoneEventSettings& Settings : ZoneEffectDefinition->Events)
			{
				if (Settings.ZoneIds.Contains(Zone.ZoneId) &&
					EarliestWarning + Settings.WarningSeconds + Settings.DurationSeconds <= LatestEnd)
				{
					Candidates.Add(&Settings);
				}
			}
			if (Candidates.IsEmpty())
			{
				continue;
			}

			const FASZoneEventSettings& Settings = *Candidates[ZoneEventRandom.RandHelper(Candidates.Num())];
			const double LatestWarning = LatestEnd - Settings.WarningSeconds - Settings.DurationSeconds;
			FASZoneEventState& Event = ZoneEvents.AddDefaulted_GetRef();
			Event.EventId = Settings.EventId;
			Event.ZoneId = Zone.ZoneId;
			Event.WarningStartServerTime = FMath::Lerp(EarliestWarning, LatestWarning, static_cast<double>(ZoneEventRandom.FRand()));
			Event.StartServerTime = Event.WarningStartServerTime + Settings.WarningSeconds;
			Event.EndServerTime = Event.StartServerTime + Settings.DurationSeconds;
			bChanged = true;
		}
	}
	if (bChanged || bNewPhase)
	{
		State.ServerWriteZoneEvents(ZoneEvents);
	}
}

#if !UE_BUILD_SHIPPING
bool UASZoneEffectComponent::StartDebugZoneEvent(FName EventId, FName ZoneId, float WarningSeconds, TOptional<float> DurationSeconds)
{
	const UWorld* World = GetWorld();
	UASMapStateComponent* State = MapState.Get();
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	if (!bRunning || bUpdating || !GetOwner() || !GetOwner()->HasAuthority() || !IsValid(ZoneEffectDefinition)
		|| !GameState || !CanRunZoneEvents(*GameState) || !State || ZoneId.IsNone())
	{
		return false;
	}

	const FASMapStateSnapshot& Snapshot = State->GetSnapshot();
	if (!Snapshot.bMapReady || !Snapshot.bMapRunning || !Snapshot.FindZone(ZoneId))
	{
		return false;
	}

	const FASZoneEventSettings* Settings = ZoneEffectDefinition->FindEvent(EventId);
	if (!Settings)
	{
		return false;
	}
	const float Duration = DurationSeconds.Get(Settings->DurationSeconds);
	if (!FMath::IsFinite(WarningSeconds) || WarningSeconds < 0.0f || !FMath::IsFinite(Duration) || Duration <= 0.0f)
	{
		return false;
	}

	const double ServerTime = GameState->GetServerWorldTimeSeconds();
	const double StartTime = ServerTime + WarningSeconds;
	const double EndTime = StartTime + Duration;
	if (EndTime <= StartTime)
	{
		return false;
	}

	UpdateZoneEvents(*State, *GameState, ServerTime);
	bZoneEventSlotUsed = true;
	ZoneEvents.RemoveAll([ZoneId](const FASZoneEventState& Event) { return Event.ZoneId == ZoneId; });
	FASZoneEventState& Event = ZoneEvents.AddDefaulted_GetRef();
	Event.EventId = EventId;
	Event.ZoneId = ZoneId;
	Event.WarningStartServerTime = ServerTime;
	Event.StartServerTime = StartTime;
	Event.EndServerTime = EndTime;
	State->ServerWriteZoneEvents(ZoneEvents);
	UpdateEffects();
	return true;
}

int32 UASZoneEffectComponent::StopDebugZoneEvents(FName ZoneId)
{
	const UWorld* World = GetWorld();
	UASMapStateComponent* State = MapState.Get();
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	if (!bRunning || bUpdating || !GetOwner() || !GetOwner()->HasAuthority() || !IsValid(ZoneEffectDefinition)
		|| !GameState || !CanRunZoneEvents(*GameState) || !State)
	{
		return INDEX_NONE;
	}

	const FASMapStateSnapshot& Snapshot = State->GetSnapshot();
	if (!Snapshot.bMapReady || !Snapshot.bMapRunning || (!ZoneId.IsNone() && !Snapshot.FindZone(ZoneId)))
	{
		return INDEX_NONE;
	}

	const double ServerTime = GameState->GetServerWorldTimeSeconds();
	UpdateZoneEvents(*State, *GameState, ServerTime);

	int32 Stopped = 0;
	for (FASZoneEventState& Event : ZoneEvents)
	{
		if ((ZoneId.IsNone() || Event.ZoneId == ZoneId)
			&& Event.WarningStartServerTime <= ServerTime && Event.EndServerTime > ServerTime)
		{
			Event.WarningStartServerTime = ServerTime;
			Event.StartServerTime = ServerTime;
			Event.EndServerTime = ServerTime;
			++Stopped;
		}
	}

	if (Stopped > 0)
	{
		UpdateZoneEvents(*State, *GameState, ServerTime);
		State->ServerWriteZoneEvents(ZoneEvents);
		UpdateEffects();
	}
	return Stopped;
}

void UASZoneEffectComponent::SetDebugRadiation(float Value)
{
	if (bUpdating)
	{
		return;
	}
	TGuardValue<bool> UpdatingGuard(bUpdating, true);
	const float Clamped = FMath::Clamp(Value, 0.0f, UASRadiationAttributeSet::MaxRadiation);
	TArray<const APawn*> Pawns;
	ASMapAbilityUtils::GetLivingPlayerPawns(GetWorld(), Pawns);
	for (const APawn* Pawn : Pawns)
	{
		UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(Pawn);
		if (!IsValid(ASC))
		{
			continue;
		}

		EnsureRadiationAttributeSet(ASC);
		FRadiationState& RadiationState = RadiationStates.FindOrAdd(ASC);
		if (RadiationState.Pawn.Get() != Pawn)
		{
			ResetRadiation(ASC, RadiationState);
			RadiationState.Pawn = Pawn;
		}
		ASC->SetNumericAttributeBase(UASRadiationAttributeSet::GetRadiationAttribute(), Clamped);
	}
}
#endif

void UASZoneEffectComponent::ResetZoneEvents()
{
	if (UASZoneStrikeSubsystem* Strikes = UWorld::GetSubsystem<UASZoneStrikeSubsystem>(GetWorld()))
	{
		Strikes->Reset();
	}
	ZoneEventMatchId = INDEX_NONE;
	ZoneEventDay = INDEX_NONE;
	ZoneEventPhase = EGamePhase::Ready;
	ZoneEventPhaseStart = 0.0;
	bZoneEventSlotUsed = false;
	ZoneEvents.Reset();
	if (UASMapStateComponent* State = MapState.Get())
	{
		State->ServerWriteZoneEvents(ZoneEvents);
	}
}

FActiveGameplayEffectHandle UASZoneEffectComponent::ApplyEffect(UAbilitySystemComponent* ASC,
	const FASZoneEffectGroup& Rows, int32 DangerLevel)
{
	const TSubclassOf<UGameplayEffect> Effect = Rows[0]->Effect;
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Effect, DangerLevel, ASC->MakeEffectContext());
	if (!Spec.IsValid())
	{
		return FActiveGameplayEffectHandle();
	}
	// 다른 시스템이 구역 효과로 바뀐 값을 구분할 수 있게 표시한다(모듈은 이 감소를 자원 소비로 치지 않는다).
	Spec.Data->AddDynamicAssetTag(ASZoneEffectComponentPrivate::GetZoneEffectTag());
	// 지속 정책과 그룹의 SetByCaller 규칙은 시작할 때 ValidateDefinition이 검사한다.
	// 주기 효과의 행 값은 초당 값이다. 한 번 실행할 때마다 주기만큼 나눠 적용한다.
	const float Period = Spec.Data->GetPeriod();
	const float PerExecutionScale = Period > 0.0f ? Period : 1.0f;
	for (const FASZoneEffectRow* Row : Rows)
	{
		if (!Row->DataTag.IsValid())
		{
			continue;
		}
		float Value = 0.0f;
		if (!Row->GetValueForLevel(DangerLevel, Value))
		{
			return FActiveGameplayEffectHandle();
		}
		Spec.Data->SetSetByCallerMagnitude(Row->DataTag, Value * PerExecutionScale);
	}
	return ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}

void UASZoneEffectComponent::SyncSlot(UAbilitySystemComponent* ASC, FEffectSlot& Slot,
	const FASZoneEffectGroup& Rows, int32 DangerLevel)
{
	const EASZoneEffectTarget Target = Rows[0]->Target;
	if (Slot.Target == Target && Slot.DangerLevel == DangerLevel && ASC->GetActiveGameplayEffect(Slot.Handle))
	{
		return;
	}

	RemoveSlot(ASC, Slot);
	Slot.Handle = ApplyEffect(ASC, Rows, DangerLevel);
	Slot.Target = Target;
	Slot.DangerLevel = DangerLevel;
}

void UASZoneEffectComponent::RemoveSlot(UAbilitySystemComponent* ASC, FEffectSlot& Slot)
{
	const FActiveGameplayEffectHandle Handle = Slot.Handle;
	// 제거 알림에서 조회할 때는 이 슬롯이 이미 비어 있어야 한다.
	Slot = FEffectSlot();
	if (IsValid(ASC) && Handle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(Handle);
	}
}

void UASZoneEffectComponent::ReleaseEntry(UAbilitySystemComponent* ASC, FEntry& Entry)
{
	for (auto& Pair : Entry.Slots)
	{
		RemoveSlot(ASC, Pair.Value);
	}
}

void UASZoneEffectComponent::RemoveEntry(UAbilitySystemComponent* ASC)
{
	FEntry Entry;
	if (Entries.RemoveAndCopyValue(ASC, Entry))
	{
		ReleaseEntry(ASC, Entry);
	}
}

void UASZoneEffectComponent::RemoveAllEffects()
{
	ResetZoneEvents();
	// 제거 알림이 발생할 때는 이미 추적 목록이 비어 있어야 한다.
	auto OldEntries = MoveTemp(Entries);
	auto OldRadiationStates = MoveTemp(RadiationStates);
	Entries.Reset();
	RadiationStates.Reset();
	LastRadiationUpdateTime.Reset();
	for (auto& Pair : OldEntries)
	{
		UAbilitySystemComponent* ASC = Pair.Key.Get();
		ReleaseEntry(ASC, Pair.Value);
	}
	for (auto& Pair : OldRadiationStates)
	{
		ResetRadiation(Pair.Key.Get(), Pair.Value);
	}
}

void UASZoneEffectComponent::HandleMapStateUpdated()
{
	UpdateEffects();
}

void UASZoneEffectComponent::HandleMatchReset()
{
	if (!bRunning || bUpdating)
	{
		return;
	}
	TGuardValue<bool> UpdatingGuard(bUpdating, true);
	RemoveAllEffects();
}

int32 UASZoneEffectComponent::GetAppliedDangerLevel(const AActor* Actor) const
{
	UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(Actor);
	const FEntry* Entry = IsValid(ASC) ? Entries.Find(ASC) : nullptr;
	const APawn* QueriedPawn = Cast<APawn>(Actor);
	if (!Entry || !Entry->Pawn.IsValid() || ASC->GetAvatarActor() != Entry->Pawn.Get()
		|| (QueriedPawn && QueriedPawn != Entry->Pawn.Get()))
	{
		return 0;
	}
	for (const auto& Pair : Entry->Slots)
	{
		if (ASC->GetActiveGameplayEffect(Pair.Value.Handle))
		{
			return Pair.Value.DangerLevel;
		}
	}
	return 0;
}

FName UASZoneEffectComponent::GetAppliedZoneEffectZone(const AActor* Actor) const
{
	UAbilitySystemComponent* ASC = ASMapAbilityUtils::FindAbilitySystemComponent(Actor);
	const FEntry* Entry = IsValid(ASC) ? Entries.Find(ASC) : nullptr;
	const APawn* QueriedPawn = Cast<APawn>(Actor);
	if (!Entry || !Entry->Pawn.IsValid() || ASC->GetAvatarActor() != Entry->Pawn.Get()
		|| (QueriedPawn && QueriedPawn != Entry->Pawn.Get()))
	{
		return NAME_None;
	}
	for (const auto& Pair : Entry->Slots)
	{
		if (!Pair.Key.ZoneId.IsNone() && ASC->GetActiveGameplayEffect(Pair.Value.Handle))
		{
			return Pair.Key.ZoneId;
		}
	}
	return NAME_None;
}

void UASZoneEffectComponent::DumpState() const
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld() || GetWorld()->GetNetMode() == NM_Client)
	{
		return;
	}
	UE_LOG(LogApocalypseSurvival, Log, TEXT("AS.Zone: %d tracked ASC(s)."), Entries.Num());
	for (const auto& Pair : Entries)
	{
		const FEntry& Entry = Pair.Value;
		const APawn* Pawn = Entry.Pawn.Get();
		const UAbilitySystemComponent* ASC = Pair.Key.Get();
		UE_LOG(LogApocalypseSurvival, Log, TEXT("  Pawn=%s Slots=%d"), *GetNameSafe(Pawn), Entry.Slots.Num());
		for (const auto& SlotPair : Entry.Slots)
		{
			const FEffectSlotKey& Key = SlotPair.Key;
			const FEffectSlot& Slot = SlotPair.Value;
			UE_LOG(LogApocalypseSurvival, Log, TEXT("    ZoneId=%s Effect=%s Target=%s DangerLevel=%d Handle=%s Valid=%s Active=%s"),
				*Key.ZoneId.ToString(), *GetNameSafe(Key.Effect.Get()),
				*StaticEnum<EASZoneEffectTarget>()->GetNameStringByValue(static_cast<int64>(Slot.Target)), Slot.DangerLevel,
				*Slot.Handle.ToString(), Slot.Handle.IsValid() ? TEXT("true") : TEXT("false"),
				ASC && ASC->GetActiveGameplayEffect(Slot.Handle) ? TEXT("true") : TEXT("false"));
		}
	}
	UE_LOG(LogApocalypseSurvival, Log, TEXT("AS.Zone: %d radiation ASC(s)."), RadiationStates.Num());
	for (const auto& Pair : RadiationStates)
	{
		const UAbilitySystemComponent* ASC = Pair.Key.Get();
		const FRadiationState& RadiationState = Pair.Value;
		const float Value = ASC && ASC->GetSet<UASRadiationAttributeSet>()
			? ASC->GetNumericAttribute(UASRadiationAttributeSet::GetRadiationAttribute()) : 0.0f;
		UE_LOG(LogApocalypseSurvival, Log, TEXT("  ASC=%s Pawn=%s Radiation=%g DamageActive=%s"),
			*GetNameSafe(ASC), *GetNameSafe(RadiationState.Pawn.Get()), Value,
			ASC && ASC->GetActiveGameplayEffect(RadiationState.DamageHandle) ? TEXT("true") : TEXT("false"));
	}
}
