#include "MapSystem/Zone/Effects/ASZoneEffectComponent.h"

#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AbilitySystemComponent.h"
#include "ApocalypseSurvival.h"
#include "Core/Framework/ASGameState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GenericTeamAgentInterface.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Vision/ASVisionAttributeSet.h"
#include "MapSystem/Vision/ASVisionSourceComponent.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/ASMapStateComponent.h"
#include "MapSystem/Zone/ASMapWorldSubsystem.h"
#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"
#include "MapSystem/Zone/ASMapGameFlowComponent.h"
#include "TimerManager.h"

namespace ASZoneEffectComponentPrivate
{
	uint8 GetTeamId(const APawn* Pawn)
	{
		const IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(Pawn);
		if (!TeamAgent && Pawn)
		{
			TeamAgent = Cast<IGenericTeamAgentInterface>(Pawn->GetController());
		}
		return TeamAgent ? TeamAgent->GetGenericTeamId().GetId() : FGenericTeamId::NoTeam.GetId();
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
	if (!ZoneEffectDefinition->ValidateDefinition(Errors))
	{
		UE_LOG(LogApocalypseSurvival, Error, TEXT("Zone effects disabled: %s"), *FString::Join(Errors, TEXT("; ")));
		return;
	}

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
	ResetSandstorms();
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
		|| !IsValid(ZoneEffectDefinition) || (GameState && Phase == EGamePhase::Ready))
	{
		ResetSandstorms();
		RemoveAllEffects();
		return;
	}
	WarnUnknownZoneRows();
	const double ServerTime = WorldState->GetServerWorldTimeSeconds();
	if (GameState)
	{
		UpdateSandstorms(*State, ServerTime);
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

	TSet<TWeakObjectPtr<UAbilitySystemComponent>> Seen;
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
		const FName ZoneId = UASMapFunctionLibrary::FindZoneIdAtLocation(this, Pawn->GetActorLocation());
		const FASZoneRuntimeState* Zone = ZoneId.IsNone() ? nullptr : State->GetSnapshot().FindZone(ZoneId);
		if (!Zone || Zone->DangerLevel < ASMap::MinDangerLevel || Zone->DangerLevel > ASMap::MaxDangerLevel
			|| ASC->HasAnyMatchingGameplayTags(ZoneEffectDefinition->BlockedTags))
		{
			RemoveEntry(ASC);
			continue;
		}

		const int32 DangerLevel = Zone->DangerLevel;
		const EASZoneEffectTarget Target = UASZoneEffectDefinition::GetTargetForTeam(ASZoneEffectComponentPrivate::GetTeamId(Pawn));
		FASZoneEffectContext Context;
		Context.Phase = Phase;
		bool bWarning = false;
		double SecondsLeft = 0.0;
		State->GetSandstormState(ZoneId, ServerTime, bWarning, Context.bSandstorm, SecondsLeft);

		TArray<FASZoneEffectGroup> Groups;
		TArray<FASZoneEffectGroup> ZoneGroups;
		ZoneEffectDefinition->FindRows(NAME_None, Target, Groups);
		ZoneEffectDefinition->FindRows(ZoneId, Target, ZoneGroups);
		Groups.Append(MoveTemp(ZoneGroups));
		Groups.RemoveAll([&Context](const FASZoneEffectGroup& Group)
		{
			const FASZoneEffectRow& Row = *Group[0];
			return !Row.MatchesPhaseAndSandstorm(Context);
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
	TArray<FString> UnknownStormZones;
	for (FName ZoneId : ZoneEffectDefinition->Sandstorm.ZoneIds)
	{
		if (!Subsystem->FindZone(ZoneId))
		{
			UnknownStormZones.AddUnique(ZoneId.ToString());
		}
	}
	if (!UnknownStormZones.IsEmpty())
	{
		UnknownStormZones.Sort();
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("AS.Zone: Sandstorm.ZoneIds has no zone in the level: %s"),
			*FString::Join(UnknownStormZones, TEXT(", ")));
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

void UASZoneEffectComponent::UpdateSandstorms(UASMapStateComponent& State, double ServerTime)
{
	const FASZoneSandstormSettings& Settings = ZoneEffectDefinition->Sandstorm;
	const FASMapStateSnapshot& Snapshot = State.GetSnapshot();
	bool bChanged = SandstormMatchId != Snapshot.MatchId;
	if (bChanged)
	{
		SandstormMatchId = Snapshot.MatchId;
		const UASMapGameFlowComponent* MapFlow = GetOwner()->FindComponentByClass<UASMapGameFlowComponent>();
		SandstormRandom.Initialize(MapFlow ? MapFlow->GetMatchSeed() : Snapshot.MatchId);
		Sandstorms.Reset();
		TSet<FName> ScheduledZones;
		for (FName ZoneId : Settings.ZoneIds)
		{
			if (!ZoneId.IsNone() && Snapshot.FindZone(ZoneId) && !ScheduledZones.Contains(ZoneId))
			{
				ScheduledZones.Add(ZoneId);
				Sandstorms.AddDefaulted_GetRef().ZoneId = ZoneId;
			}
		}
	}

#if !UE_BUILD_SHIPPING
	// 자동 일정에 없는 구역에서 디버그로 시작한 폭풍은 한 번만 진행한다.
	bChanged |= Sandstorms.RemoveAll([&Settings, ServerTime](const FASZoneSandstormState& Storm)
	{
		return Storm.EndServerTime <= ServerTime && !Settings.ZoneIds.Contains(Storm.ZoneId);
	}) > 0;
#endif

	for (FASZoneSandstormState& Storm : Sandstorms)
	{
		if (Storm.EndServerTime > ServerTime)
		{
			continue;
		}

		// 첫 일정은 맵 실행 시, 이후 일정은 직전 폭풍이 끝난 뒤 구역별로 추첨한다.
		const double Interval = SandstormRandom.FRandRange(Settings.MinIntervalSeconds, Settings.MaxIntervalSeconds);
		const double NextStart = Storm.EndServerTime + Interval;
		Storm.StartServerTime = Storm.EndServerTime > 0.0 && NextStart > ServerTime ? NextStart : ServerTime + Interval;
		Storm.WarningStartServerTime = FMath::Max(ServerTime, Storm.StartServerTime - Settings.WarningSeconds);
		Storm.EndServerTime = Storm.StartServerTime + Settings.DurationSeconds;
		bChanged = true;
	}
	if (bChanged)
	{
		State.ServerWriteSandstorms(Sandstorms);
	}
}

#if !UE_BUILD_SHIPPING
bool UASZoneEffectComponent::StartDebugSandstorm(FName ZoneId, float WarningSeconds, TOptional<float> DurationSeconds)
{
	const UWorld* World = GetWorld();
	UASMapStateComponent* State = MapState.Get();
	const AASGameState* GameState = World ? World->GetGameState<AASGameState>() : nullptr;
	if (!bRunning || bUpdating || !GetOwner() || !GetOwner()->HasAuthority() || !IsValid(ZoneEffectDefinition)
		|| !GameState || GameState->GetCurrentPhase() == EGamePhase::Ready || !State || ZoneId.IsNone())
	{
		return false;
	}

	const FASMapStateSnapshot& Snapshot = State->GetSnapshot();
	if (!Snapshot.bMapReady || !Snapshot.bMapRunning || !Snapshot.FindZone(ZoneId))
	{
		return false;
	}

	const float Duration = DurationSeconds.Get(ZoneEffectDefinition->Sandstorm.DurationSeconds);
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

	// 같은 일정 배열을 교체해 폭풍이 끝나면 기존 스케줄러가 다음 일정을 잡게 한다.
	UpdateSandstorms(*State, ServerTime);
	FASZoneSandstormState* Storm = Sandstorms.FindByPredicate([ZoneId](const FASZoneSandstormState& Candidate)
	{
		return Candidate.ZoneId == ZoneId;
	});
	if (!Storm)
	{
		Storm = &Sandstorms.AddDefaulted_GetRef();
		Storm->ZoneId = ZoneId;
	}
	Storm->WarningStartServerTime = ServerTime;
	Storm->StartServerTime = StartTime;
	Storm->EndServerTime = EndTime;
	State->ServerWriteSandstorms(Sandstorms);
	UpdateEffects();
	return true;
}
#endif

void UASZoneEffectComponent::ResetSandstorms()
{
	SandstormMatchId = INDEX_NONE;
	Sandstorms.Reset();
	if (UASMapStateComponent* State = MapState.Get())
	{
		State->ServerWriteSandstorms(Sandstorms);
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
	static const FGameplayTag ZoneEffectTag = FGameplayTag::RequestGameplayTag(TEXT("Effect.Zone"));
	Spec.Data->AddDynamicAssetTag(ZoneEffectTag);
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
	// 제거 알림이 발생할 때는 이미 추적 목록이 비어 있어야 한다.
	auto OldEntries = MoveTemp(Entries);
	Entries.Reset();
	for (auto& Pair : OldEntries)
	{
		UAbilitySystemComponent* ASC = Pair.Key.Get();
		ReleaseEntry(ASC, Pair.Value);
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
	ResetSandstorms();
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
}
