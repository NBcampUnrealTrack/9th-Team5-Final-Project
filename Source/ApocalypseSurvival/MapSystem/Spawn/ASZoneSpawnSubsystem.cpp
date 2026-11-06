#include "MapSystem/Spawn/ASZoneSpawnSubsystem.h"

#include "ApocalypseSurvival.h"
#include "AbilitySystemComponent.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GAS/ASAbilityTags.h"
#include "MapSystem/Shared/ASMapAbilityUtils.h"
#include "MapSystem/Spawn/ASCampMonsterAIController.h"
#include "MapSystem/Spawn/ASSpawnDefinition.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Zone/ASMapZone.h"
#include "MapSystem/Zone/Core/ASMapDefinition.h"
#include "MapSystem/Zone/Core/ASMapFunctionLibrary.h"
#include "MapSystem/Zone/Core/ASMapStateComponent.h"
#include "MapSystem/Zone/Core/ASMapWorldSubsystem.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntitySubsystem.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

namespace
{
	template <typename T>
	void Shuffle(TArray<T>& Items, FRandomStream& Random)
	{
		for (int32 Index = Items.Num() - 1; Index > 0; --Index)
		{
			Items.Swap(Index, Random.RandRange(0, Index));
		}
	}

	bool IsInsideAnyCircle(const FVector& Location, TConstArrayView<FVector> Centers, float Radius)
	{
		for (const FVector& Center : Centers)
		{
			if (FVector::DistSquared2D(Location, Center) <= FMath::Square(Radius))
			{
				return true;
			}
		}
		return false;
	}
}

bool UASZoneSpawnSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASZoneSpawnSubsystem::Deinitialize()
{
	StopAll();
	FieldPacks.Reset();
	Camps.Reset();
	WavePack.Members.Reset();
	SpawnDefinition = nullptr;
	Super::Deinitialize();
}

TStatId UASZoneSpawnSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UASZoneSpawnSubsystem, STATGROUP_Tickables);
}

void UASZoneSpawnSubsystem::Activate()
{
	bActivationAttempted = true;
	const UASMapDefinition* MapDefinition = UASMapFunctionLibrary::GetMapDefinition(this);
	UASSpawnDefinition* Definition = MapDefinition ? MapDefinition->SpawnDefinition.Get() : nullptr;
	if (!IsValid(Definition))
	{
		return;
	}

	TArray<FString> Errors;
	if (!Definition->Validate(Errors))
	{
		for (const FString& Error : Errors)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] %s"), *Error);
		}
		return;
	}
	SpawnDefinition = Definition;
	Random.GenerateNewSeed();

	TSet<FName> ZoneIds;
	TSet<int32> PointCampIds;
	if (const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this))
	{
		for (const AASMapZone* Zone : MapWorld->GetZones())
		{
			ZoneIds.Add(Zone->GetZoneId());
			for (const FASZoneCampPoint& Point : Zone->GetCampSpawnTransforms())
			{
				PointCampIds.Add(Point.CampId);
			}
		}
	}
	if (Definition->ZoneMonsterSpawnTable)
	{
		TArray<FASZoneMonsterSpawnRow*> Rows;
		Definition->ZoneMonsterSpawnTable->GetAllRows(TEXT("ZoneSpawnActivation"), Rows);
		for (const FASZoneMonsterSpawnRow* Row : Rows)
		{
			if (!Row->ZoneId.IsNone() && !ZoneIds.Contains(Row->ZoneId))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] ZoneMonsterSpawnTable references unknown zone '%s'."), *Row->ZoneId.ToString());
			}
		}
	}
	TSet<int32> RowCampIds;
	if (Definition->CampTable)
	{
		TArray<FASZoneCampRow*> Rows;
		Definition->CampTable->GetAllRows(TEXT("ZoneSpawnActivation"), Rows);
		for (const FASZoneCampRow* Row : Rows)
		{
			RowCampIds.Add(Row->CampId);
			if (!PointCampIds.Contains(Row->CampId))
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] CampTable CampId %d has no camp points."), Row->CampId);
			}
		}
	}
	for (int32 CampId : PointCampIds)
	{
		if (!RowCampIds.Contains(CampId))
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] CampId %d has points but no CampTable row."), CampId);
		}
	}
}

void UASZoneSpawnSubsystem::HandleDayStarted(int32 Day)
{
	if (!bActivationAttempted)
	{
		Activate();
	}
	if (!IsActive())
	{
		return;
	}

	StopWave();
	bRunning = true;
	SettleCampDeaths();
	GatherCamps();
	for (auto& Pair : Camps)
	{
		Pair.Value.bDataWarningLogged = false;
		Pair.Value.PendingGroupIndex = INDEX_NONE;
	}
	UpdateFieldPacks();
	SpawnDayCycle();
	GetWorld()->GetTimerManager().SetTimer(DaySpawnTimer, this, &UASZoneSpawnSubsystem::SpawnDayCycle,
		FMath::Max(0.01f, SpawnDefinition->DaySpawnInterval), true);
}

void UASZoneSpawnSubsystem::HandleNightStarted(int32 Day)
{
	// 이미 밤으로 바뀐 뒤라, 아직 정산하지 않은 사망은 낮에 일어난 것으로 처리한다.
	SettleCampDeathsInternal(false);
	if (!bActivationAttempted)
	{
		Activate();
	}
	if (!IsActive())
	{
		return;
	}
	StopWave();
	GetWorld()->GetTimerManager().ClearTimer(DaySpawnTimer);
	bRunning = true;
	WavePack.Members.RemoveAll([this](const FPackMember& Member)
	{
		FVector Location;
		return !GetAliveMemberLocation(Member, Location);
	});

	int32 ExistingCount = 0;
	const auto CountActors = [this, &ExistingCount](const FSpawnPack& Pack)
	{
		for (const FPackMember& Member : Pack.Members)
		{
			FVector Location;
			if (!Member.Entity.IsSet() && GetAliveMemberLocation(Member, Location))
			{
				++ExistingCount;
			}
		}
	};
	for (const FFieldPack& Field : FieldPacks)
	{
		CountActors(Field.Pack);
	}
	CountActors(WavePack);
	if (UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
	{
		int32 Count = Mass->SetManagedMonsterWorldBehavior(EASMassMonsterWorldBehavior::NightAssault);
		if (UMassEntitySubsystem* Entities = GetWorld()->GetSubsystem<UMassEntitySubsystem>())
		{
			FMassEntityManager& Manager = Entities->GetMutableEntityManager();
			for (const auto& Pair : Camps)
			{
				for (const FPackMember& Member : Pair.Value.Pack.Members)
				{
					FVector Location;
					if (!Member.Entity.IsSet() || !GetAliveMemberLocation(Member, Location))
					{
						continue;
					}
					if (FASMassMonsterBehaviorFragment* Behavior = Manager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Member.Entity))
					{
						Behavior->WorldBehavior = EASMassMonsterWorldBehavior::DayTerritory;
						--Count;
					}
				}
			}
		}
		ExistingCount += FMath::Max(0, Count);
	}
	if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
	{
		GameMode->ReportWaveSpawned(ExistingCount);
	}

	const FASZoneNightWaveRow* Wave = nullptr;
	if (SpawnDefinition->NightWaveTable)
	{
		TArray<FASZoneNightWaveRow*> Rows;
		SpawnDefinition->NightWaveTable->GetAllRows(TEXT("ZoneSpawnNight"), Rows);
		for (const FASZoneNightWaveRow* Row : Rows)
		{
			if (Row->Day <= Day && (!Wave || Row->Day > Wave->Day))
			{
				Wave = Row;
			}
		}
	}
	if (!Wave)
	{
		return;
	}
	for (const FASZoneNightWaveGroup& Entry : Wave->MonsterGroups)
	{
		if (const FASMonsterSpawnGroupDataRow* Group = FindSpawnGroup(Entry.MonsterGroupIndex))
		{
			for (int32 Repeat = 0; Repeat < Entry.RepeatCount; ++Repeat)
			{
				for (const FASMonsterSpawnGroupUnitEntry& Unit : Group->Units)
				{
					for (int32 Index = 0; Index < Unit.Count; ++Index)
					{
						FASMonsterSpawnGroupUnitEntry& Pending = PendingWaveUnits.Add_GetRef(Unit);
						Pending.Count = 1;
					}
				}
			}
		}
	}
	if (PendingWaveUnits.IsEmpty())
	{
		return;
	}
	Shuffle(PendingWaveUnits, Random);
	WaveChunk = ASSpawnRules::GetNightChunkCount(PendingWaveUnits.Num(), Wave->PercentPerInterval);
	if (const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
		GameState && GameState->GetCurrentPhase() == EGamePhase::Night)
	{
		const float LastChunkTime = ASSpawnRules::GetNightLastChunkTime(PendingWaveUnits.Num(),
			Wave->PercentPerInterval, Wave->FirstSpawnDelay, Wave->IntervalSeconds);
		const float RemainingTime = GameState->GetPhaseRemainingTime();
		if (RemainingTime > 0.0f && LastChunkTime > RemainingTime)
		{
			UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Last night chunk at %.1fs exceeds remaining night length %.1fs."), LastChunkTime, RemainingTime);
		}
	}
	GetWorld()->GetTimerManager().SetTimer(WaveSpawnTimer, this, &UASZoneSpawnSubsystem::SpawnWaveTick,
		Wave->IntervalSeconds, true, Wave->FirstSpawnDelay);
}

void UASZoneSpawnSubsystem::StopWave()
{
	GetWorld()->GetTimerManager().ClearTimer(WaveSpawnTimer);
	PendingWaveUnits.Reset();
	WaveDue = 0;
	WaveChunk = 0;
}

void UASZoneSpawnSubsystem::HandleNightEnded()
{
	StopWave();
	SettleCampDeaths();
}

bool UASZoneSpawnSubsystem::IsNightSpawnFinished() const
{
	return !IsActive() || PendingWaveUnits.IsEmpty();
}

void UASZoneSpawnSubsystem::SpawnWaveTick()
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	if (!IsActive() || !GameState || GameState->GetCurrentPhase() != EGamePhase::Night || PendingWaveUnits.IsEmpty())
	{
		StopWave();
		return;
	}
	WaveDue = ASSpawnRules::AccumulateNightDue(WaveDue, WaveChunk, PendingWaveUnits.Num());
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld)
	{
		return;
	}
	struct FCandidate
	{
		AASMapZone* Zone;
		FTransform Transform;
	};
	TArray<FCandidate> Candidates;
	const TArray<FVector> Players = GetLivingPlayerLocations();
	for (AASMapZone* Zone : MapWorld->GetZones())
	{
		// 구역의 각 종류/인덱스를 한 번씩만 순회해 겹친 플레이어 원에서도 중복되지 않는다.
		for (const TArray<FTransform>& Points : { Zone->GetNightSpawnTransforms(), Zone->GetSpawnTransforms() })
		{
			for (const FTransform& Point : Points)
			{
				if (IsInsideAnyCircle(Point.GetLocation(), Players, SpawnDefinition->NightCircleRadius) && !IsSeen(Point.GetLocation()))
				{
					Candidates.Add({ Zone, Point });
				}
			}
		}
	}
	if (Candidates.IsEmpty())
	{
		return;
	}
	Shuffle(Candidates, Random);
	TMap<AASMapZone*, TArray<FVector>> UsedLocations;
	int32 Spawned = 0;
	int32 CandidateIndex = 0;
	for (int32 Index = PendingWaveUnits.Num() - 1; Index >= 0 && Spawned < WaveDue; --Index)
	{
		const FCandidate& Candidate = Candidates[CandidateIndex++ % Candidates.Num()];
		FSpawnPack Pack = SpawnUnits(MakeArrayView(&PendingWaveUnits[Index], 1),
			MakeArrayView(&Candidate.Transform, 1), Candidate.Zone->GetSpawnSettings(), EPackRole::Wave,
			&UsedLocations.FindOrAdd(Candidate.Zone));
		if (!Pack.Members.IsEmpty())
		{
			Spawned += Pack.Members.Num();
			WavePack.Members.Append(MoveTemp(Pack.Members));
			PendingWaveUnits.RemoveAt(Index, 1, EAllowShrinking::No);
		}
	}
	WaveDue -= Spawned;
	if (Spawned > 0)
	{
		if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
		{
			GameMode->ReportWaveSpawned(Spawned);
		}
	}
	if (PendingWaveUnits.IsEmpty())
	{
		StopWave();
	}
}

void UASZoneSpawnSubsystem::StopAll()
{
	if (!IsActive())
	{
		return;
	}
	bRunning = false;
	StopWave();
	GetWorld()->GetTimerManager().ClearTimer(DaySpawnTimer);
	for (auto& Pair : Camps)
	{
		Pair.Value.SpawnAt = -1.0;
	}
	for (FFieldPack& Field : FieldPacks)
	{
		Field.OutsideSince = -1.0;
	}
}

void UASZoneSpawnSubsystem::Tick(float DeltaTime)
{
	if (!IsActive())
	{
		return;
	}
	SettleCampDeaths();
	UpdateFieldPacks();
	if (bRunning)
	{
		SpawnDueCamps();
	}
}

bool UASZoneSpawnSubsystem::IsDay() const
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	return GameState && GameState->GetCurrentPhase() == EGamePhase::Day;
}

bool UASZoneSpawnSubsystem::IsSeen(const FVector& Location) const
{
	if (!FogOfWarManager.IsValid())
	{
		for (TActorIterator<AASFogOfWarManager> It(GetWorld()); It; ++It)
		{
			FogOfWarManager = *It;
			break;
		}
	}
	const AASFogOfWarManager* Manager = FogOfWarManager.Get();
	if (!Manager)
	{
		return false;
	}
	if (!Manager->HasLocalVisionMask())
	{
		// 마스크가 아직 만들어지지 않았으면 생성을 기다린다.
		return true;
	}
	// 리슨 서버/스탠드얼론 전용: 호스트의 로컬 팀 마스크는 같은 팀의 모든 시야 소스를 합친다.
	// 시야 경계에서 몬스터가 갑자기 나타나지 않도록 버퍼 여유를 의도적으로 둔다.
	return Manager->IsLocationInLocalVisionBuffer(Location);
}

bool UASZoneSpawnSubsystem::GetZoneDanger(FName ZoneId, int32& OutDanger) const
{
	const UASMapStateComponent* State = UASMapFunctionLibrary::GetMapStateComponent(this);
	FASZoneRuntimeState ZoneState;
	if (!State || !State->GetZoneState(ZoneId, ZoneState))
	{
		return false;
	}
	OutDanger = ZoneState.DangerLevel;
	return true;
}

TArray<FVector> UASZoneSpawnSubsystem::GetLivingPlayerLocations() const
{
	TArray<FVector> Locations;
	if (const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>())
	{
		for (const APlayerState* PlayerState : GameState->PlayerArray)
		{
			const APawn* Pawn = IsValid(PlayerState) ? PlayerState->GetPawn() : nullptr;
			if (!IsValid(Pawn))
			{
				continue;
			}
			const UAbilitySystemComponent* AbilitySystem = ASMapAbilityUtils::FindAbilitySystemComponent(Pawn);
			if (AbilitySystem && !AbilitySystem->HasMatchingGameplayTag(ASGameplayTags::State_Dead))
			{
				Locations.Add(Pawn->GetActorLocation());
			}
		}
	}
	return Locations;
}

bool UASZoneSpawnSubsystem::GetAliveMemberLocation(const FPackMember& Member, FVector& Out) const
{
	if (!Member.Entity.IsSet())
	{
		const AASMonsterCharacter* Monster = Member.Actor.Get();
		if (!IsValid(Monster) || Monster->IsActorBeingDestroyed() || Monster->IsDead())
		{
			return false;
		}
		Out = Monster->GetActorLocation();
		return true;
	}

	const UMassEntitySubsystem* Mass = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	if (!Mass)
	{
		return false;
	}
	const FMassEntityManager& Manager = Mass->GetEntityManager();
	if (!Manager.IsEntityValid(Member.Entity))
	{
		return false;
	}
	const FASMassMonsterHealthFragment* Health = Manager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Member.Entity);
	const FTransformFragment* Transform = Manager.GetFragmentDataPtr<FTransformFragment>(Member.Entity);
	if (!Health || !(Health->CurrentHealth > 0.0f) || !Transform)
	{
		return false;
	}
	Out = Transform->GetTransform().GetLocation();
	return true;
}

bool UASZoneSpawnSubsystem::IsMassDeathPending(const FPackMember& Member) const
{
	const UMassEntitySubsystem* Mass = Member.Entity.IsSet()
		? GetWorld()->GetSubsystem<UMassEntitySubsystem>() : nullptr;
	if (!Mass || !Mass->GetEntityManager().IsEntityValid(Member.Entity))
	{
		return false;
	}
	const FASMassMonsterHealthFragment* Health = Mass->GetEntityManager().GetFragmentDataPtr<FASMassMonsterHealthFragment>(Member.Entity);
	return Health && Health->CurrentHealth <= 0.0f && !Health->bDeathTimerStarted;
}

void UASZoneSpawnSubsystem::GetAlivePackLocations(const FSpawnPack& Pack, TArray<FVector>& Out) const
{
	for (const FPackMember& Member : Pack.Members)
	{
		FVector Location;
		if (GetAliveMemberLocation(Member, Location))
		{
			Out.Add(Location);
		}
	}
}

bool UASZoneSpawnSubsystem::HasLivingMembers(const FSpawnPack& Pack) const
{
	for (const FPackMember& Member : Pack.Members)
	{
		FVector Location;
		if (GetAliveMemberLocation(Member, Location))
		{
			return true;
		}
	}
	return false;
}

void UASZoneSpawnSubsystem::GetAliveCampMonsterLocations(TArray<FVector>& Out) const
{
	if (!IsActive())
	{
		return;
	}
	Out.Reset();
	for (const auto& Pair : Camps)
	{
		GetAlivePackLocations(Pair.Value.Pack, Out);
	}
}

void UASZoneSpawnSubsystem::GetAliveWaveMonsterLocations(TArray<FVector>& Out) const
{
	Out.Reset();
	if (IsActive())
	{
		GetAlivePackLocations(WavePack, Out);
	}
}

const FASMonsterSpawnGroupDataRow* UASZoneSpawnSubsystem::FindSpawnGroup(int32 GroupIndex, bool bWarnIfMissing) const
{
	if (SpawnDefinition->MonsterSpawnGroupTable)
	{
		TArray<FASMonsterSpawnGroupDataRow*> Rows;
		SpawnDefinition->MonsterSpawnGroupTable->GetAllRows(TEXT("ZoneSpawnPack"), Rows);
		for (const FASMonsterSpawnGroupDataRow* Row : Rows)
		{
			if (Row->GroupIndex == GroupIndex)
			{
				return Row;
			}
		}
	}
	if (bWarnIfMissing)
	{
		UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] MonsterSpawnGroupTable has no GroupIndex %d."), GroupIndex);
	}
	return nullptr;
}


UASZoneSpawnSubsystem::FSpawnPack UASZoneSpawnSubsystem::SpawnUnits(TConstArrayView<FASMonsterSpawnGroupUnitEntry> Units,
	TArrayView<const FTransform> AnchorPoints, const FASZoneSpawnSettings& Settings, EPackRole Role,
	TArray<FVector>* BatchLocations)
{
	FSpawnPack Pack;
	UWorld* World = GetWorld();
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (AnchorPoints.IsEmpty() || (Role == EPackRole::Wave && !NavSys))
	{
		return Pack;
	}
	UASMassMonsterSubsystem* Mass = World->GetSubsystem<UASMassMonsterSubsystem>();
	const TArray<FVector> Players = Role == EPackRole::Field ? GetLivingPlayerLocations() : TArray<FVector>();
	TArray<FVector> LocalLocations;
	TArray<FVector>& UsedLocations = BatchLocations ? *BatchLocations : LocalLocations;
	int32 AnchorIndex = 0;
	for (const FASMonsterSpawnGroupUnitEntry& Unit : Units)
	{
		if (Unit.Count <= 0)
		{
			continue;
		}
		const bool bMass = Unit.SpawnBackend == EASMonsterSpawnBackend::Mass;
		UMassEntityConfigAsset* Config = bMass ? Unit.MassEntityConfig.LoadSynchronous() : nullptr;
		const TSubclassOf<AASMonsterCharacter> MonsterClass = bMass ? nullptr : Unit.MonsterClass.LoadSynchronous();
		if ((bMass && (!Config || !Mass)) || (!bMass && !MonsterClass))
		{
			if (Role == EPackRole::Camp)
			{
				UE_LOG(LogApocalypseSurvival, Verbose, TEXT("[ZoneSpawn] Unavailable monster class or Mass config/subsystem."));
			}
			else
			{
				UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Unavailable monster class or Mass config/subsystem."));
			}
			AnchorIndex += Unit.Count;
			continue;
		}

		TArray<FTransform> MassTransforms;
		for (int32 Index = 0; Index < Unit.Count; ++Index)
		{
			const FTransform& Anchor = AnchorPoints[AnchorIndex++ % AnchorPoints.Num()];
			FVector BestLocation = FVector::ZeroVector;
			float BestNearestDistance = -1.0f;
			bool bFound = false;
			for (int32 Attempt = 0; Attempt < 24; ++Attempt)
			{
				FVector Location = Anchor.GetLocation() + FVector(FMath::RandPointInCircle(FMath::Max(0.0f, Settings.ScatterRadius)), 0.0f);
				if (NavSys)
				{
					FNavLocation Projected;
					if (!NavSys->ProjectPointToNavigation(Location, Projected, FVector(100.0f, 100.0f, 500.0f)))
					{
						continue;
					}
					Location = Projected.Location;
				}
				if (IsSeen(Location))
				{
					continue;
				}
				float NearestDistance = TNumericLimits<float>::Max();
				for (const FVector& Used : UsedLocations)
				{
					NearestDistance = FMath::Min(NearestDistance, static_cast<float>(FVector::Dist2D(Location, Used)));
				}
				if (NearestDistance > BestNearestDistance)
				{
					BestNearestDistance = NearestDistance;
					BestLocation = Location;
					bFound = true;
				}
				if (NearestDistance >= FMath::Max(0.0f, Settings.MinSpawnSpacing))
				{
					break;
				}
			}
			if (!bFound || (Role == EPackRole::Wave && BestNearestDistance < FMath::Max(0.0f, Settings.MinSpawnSpacing))
				|| (Role == EPackRole::Field && !IsInsideAnyCircle(BestLocation, Players, SpawnDefinition->DayCircleRadius)))
			{
				continue;
			}
			UsedLocations.Add(BestLocation);
			const FTransform Transform(Anchor.GetRotation(), BestLocation);
			if (bMass)
			{
				MassTransforms.Add(Transform);
				continue;
			}

			AASMonsterCharacter* Monster = World->SpawnActorDeferred<AASMonsterCharacter>(MonsterClass,
				Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
			if (Monster)
			{
				const FASMassMonsterHomeSettings& Home = Settings.Home;
				Monster->SetDayBehavior(Role == EPackRole::Wave ? EASMonsterDayBehavior::NightOnly : EASMonsterDayBehavior::ProximityAggro);
				if (Role != EPackRole::Wave)
				{
					Monster->ConfigureSpawnHome(BestLocation, Home.LeashRadius, Home.ReturnAcceptanceRadius,
						Home.ReturnHealthPercentPerSecond, Home.DetectionRadius, Home.LoseTargetRadius,
						Home.ReturnMoveSpeedMultiplier);
				}
				if (Role == EPackRole::Camp)
				{
					Monster->AIControllerClass = AASCampMonsterAIController::StaticClass();
				}
				Monster->FinishSpawning(Transform);
				if (IsSeen(Monster->GetActorLocation()))
				{
					Monster->Destroy();
					continue;
				}
				FPackMember& Member = Pack.Members.AddDefaulted_GetRef();
				Member.Actor = Monster;
				FVector Location;
				Member.bDeathHandled = !GetAliveMemberLocation(Member, Location);
			}
		}
		if (!MassTransforms.IsEmpty())
		{
			TArray<FMassEntityHandle> Entities;
			const FASMassMonsterSpawnResult Result = Mass->SpawnMonsters(*Config, MassTransforms,
				Role == EPackRole::Wave ? EASMassMonsterWorldBehavior::NightAssault : EASMassMonsterWorldBehavior::DayTerritory, Entities);
			if (!Result.IsSuccess())
			{
				if (Role == EPackRole::Camp)
				{
					UE_LOG(LogApocalypseSurvival, Verbose, TEXT("[ZoneSpawn] Mass spawn failed: %s"), *Result.ErrorMessage);
				}
				else
				{
					UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] Mass spawn failed: %s"), *Result.ErrorMessage);
				}
			}
			if (Role != EPackRole::Wave)
			{
				Mass->ConfigureMonsterHomes(Entities, Settings.Home);
			}
			for (const FMassEntityHandle Entity : Entities)
			{
				FPackMember& Member = Pack.Members.AddDefaulted_GetRef();
				Member.Entity = Entity;
				FVector Location;
				Member.bDeathHandled = !GetAliveMemberLocation(Member, Location);
			}
		}
	}
	return Pack;
}

void UASZoneSpawnSubsystem::SpawnDayCycle()
{
	if (!IsActive() || !bRunning)
	{
		return;
	}
	if (!IsDay())
	{
		GetWorld()->GetTimerManager().ClearTimer(DaySpawnTimer);
		return;
	}
	UpdateFieldPacks();
	const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this);
	if (!MapWorld || !SpawnDefinition->ZoneMonsterSpawnTable)
	{
		return;
	}
	const TArray<FVector> Players = GetLivingPlayerLocations();
	const float Radius = SpawnDefinition->DayCircleRadius;
	const double Now = GetWorld()->GetTimeSeconds();
	struct FCandidate
	{
		AASMapZone* Zone;
		int32 PointIndex;
		FTransform Transform;
	};
	TArray<FCandidate> Candidates;
	// 지점별로 한 번만 순회하므로 플레이어 원이 겹쳐도 중복되지 않는다.
	for (AASMapZone* Zone : MapWorld->GetZones())
	{
		const TArray<FTransform> Points = Zone->GetSpawnTransforms();
		for (int32 Index = 0; Index < Points.Num(); ++Index)
		{
			const FVector Location = Points[Index].GetLocation();
			if (!IsInsideAnyCircle(Location, Players, Radius) || IsSeen(Location))
			{
				continue;
			}
			const FFieldPack* Previous = FieldPacks.FindByPredicate([Zone, Index](const FFieldPack& Field)
			{
				return Field.Pack.Zone == Zone && Field.Pack.PointIndex == Index;
			});
			if (Previous && (HasLivingMembers(Previous->Pack)
				|| (Previous->LastDeathTime >= 0.0 && Now < Previous->LastDeathTime + SpawnDefinition->PointReuseCooldown)))
			{
				continue;
			}
			Candidates.Add({ Zone, Index, Points[Index] });
		}
	}
	Shuffle(Candidates, Random);

	TArray<FVector> AliveLocations;
	for (const FFieldPack& Field : FieldPacks)
	{
		GetAlivePackLocations(Field.Pack, AliveLocations);
	}
	TArray<FASZoneMonsterSpawnRow*> Rows;
	SpawnDefinition->ZoneMonsterSpawnTable->GetAllRows(TEXT("ZoneSpawnDay"), Rows);
	int32 PickedCount = 0;
	for (const FCandidate& Candidate : Candidates)
	{
		if (PickedCount >= SpawnDefinition->MaxSpawnPointsPerCycle || AliveLocations.Num() >= SpawnDefinition->MaxFieldMonstersTotal)
		{
			break;
		}
		int32 Danger;
		if (!GetZoneDanger(Candidate.Zone->GetZoneId(), Danger))
		{
			continue;
		}
		TArray<const FASZoneMonsterSpawnRow*> EligibleRows;
		TArray<float> Weights;
		for (const FASZoneMonsterSpawnRow* Row : Rows)
		{
			if (ASSpawnRules::IsZoneSpawnRowEligible(*Row, Candidate.Zone->GetZoneId(), Danger))
			{
				EligibleRows.Add(Row);
				Weights.Add(Row->Weight);
			}
		}
		const int32 Selected = ASSpawnRules::PickWeightedIndex(Weights, Random);
		if (Selected == INDEX_NONE)
		{
			continue;
		}
		const FASMonsterSpawnGroupDataRow* Group = FindSpawnGroup(EligibleRows[Selected]->MonsterGroupIndex);
		if (!Group)
		{
			continue;
		}
		int64 GroupSize = 0;
		for (const FASMonsterSpawnGroupUnitEntry& Unit : Group->Units)
		{
			GroupSize += FMath::Max(0, Unit.Count);
		}
		if (AliveLocations.Num() + GroupSize > SpawnDefinition->MaxFieldMonstersTotal)
		{
			continue;
		}
		bool bPlayerAtCap = false;
		for (const FVector& Player : Players)
		{
			if (FVector::DistSquared2D(Candidate.Transform.GetLocation(), Player) > FMath::Square(Radius))
			{
				continue;
			}
			int32 Count = 0;
			for (const FVector& Location : AliveLocations)
			{
				Count += FVector::DistSquared2D(Location, Player) <= FMath::Square(Radius) ? 1 : 0;
			}
			if (Count + GroupSize > SpawnDefinition->MaxFieldMonstersPerPlayer)
			{
				bPlayerAtCap = true;
				break;
			}
		}
		if (bPlayerAtCap)
		{
			continue;
		}
		FSpawnPack Pack = SpawnUnits(MakeArrayView(Group->Units),
			MakeArrayView(&Candidate.Transform, 1), Candidate.Zone->GetSpawnSettings(), EPackRole::Field);
		if (Pack.Members.IsEmpty())
		{
			continue;
		}
		++PickedCount;
		Pack.Zone = Candidate.Zone;
		Pack.PointIndex = Candidate.PointIndex;
		GetAlivePackLocations(Pack, AliveLocations);
		FFieldPack* Field = FieldPacks.FindByPredicate([&Candidate](const FFieldPack& Entry)
		{
			return Entry.Pack.Zone == Candidate.Zone && Entry.Pack.PointIndex == Candidate.PointIndex;
		});
		if (!Field)
		{
			Field = &FieldPacks.AddDefaulted_GetRef();
		}
		Field->Pack = MoveTemp(Pack);
		Field->LastDeathTime = -1.0;
		Field->OutsideSince = -1.0;
	}
}

void UASZoneSpawnSubsystem::DestroyPack(FSpawnPack& Pack)
{
	TArray<FMassEntityHandle> Entities;
	for (const FPackMember& Member : Pack.Members)
	{
		if (Member.Entity.IsSet())
		{
			Entities.Add(Member.Entity);
		}
		else if (AASMonsterCharacter* Monster = Member.Actor.Get(); IsValid(Monster) && !Monster->IsDead())
		{
			Monster->Destroy();
		}
	}
	if (UASMassMonsterSubsystem* Mass = GetWorld()->GetSubsystem<UASMassMonsterSubsystem>())
	{
		Mass->DestroyMonsters(Entities);
	}
	Pack.Members.Reset();
}

void UASZoneSpawnSubsystem::UpdateFieldPacks()
{
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bCanDespawn = bRunning && IsDay();
	const TArray<FVector> Players = bCanDespawn ? GetLivingPlayerLocations() : TArray<FVector>();
	for (int32 Index = FieldPacks.Num() - 1; Index >= 0; --Index)
	{
		FFieldPack& Field = FieldPacks[Index];
		TArray<FVector> Locations;
		GetAlivePackLocations(Field.Pack, Locations);
		if (Locations.IsEmpty())
		{
			if (Field.LastDeathTime < 0.0)
			{
				Field.LastDeathTime = Now;
				Field.Pack.Members.Reset();
			}
			Field.OutsideSince = -1.0;
			if (Field.LastDeathTime + SpawnDefinition->PointReuseCooldown <= Now)
			{
				FieldPacks.RemoveAtSwap(Index);
			}
			continue;
		}
		const bool bKeep = !bCanDespawn || Locations.ContainsByPredicate([this, &Players](const FVector& Location)
		{
			return IsInsideAnyCircle(Location, Players, SpawnDefinition->DayCircleRadius) || IsSeen(Location);
		});
		if (bKeep)
		{
			Field.OutsideSince = -1.0;
			continue;
		}
		if (Field.OutsideSince < 0.0)
		{
			Field.OutsideSince = Now;
		}
		if (Now - Field.OutsideSince >= SpawnDefinition->FieldDespawnDelay)
		{
			DestroyPack(Field.Pack);
			FieldPacks.RemoveAtSwap(Index);
		}
	}
}

void UASZoneSpawnSubsystem::GatherCamps()
{
	for (auto& Pair : Camps)
	{
		Pair.Value.Zone.Reset();
		Pair.Value.Anchors.Reset();
		Pair.Value.Row = nullptr;
	}
	if (const UASMapWorldSubsystem* MapWorld = UASMapWorldSubsystem::Get(this))
	{
		for (AASMapZone* Zone : MapWorld->GetZones())
		{
			for (const FASZoneCampPoint& Point : Zone->GetCampSpawnTransforms())
			{
				if (Point.CampId < 1)
				{
					continue;
				}
				FCamp& Camp = Camps.FindOrAdd(Point.CampId);
				if (!Camp.Zone.IsValid())
				{
					Camp.Zone = Zone;
				}
				Camp.Anchors.Add(Point.Transform);
			}
		}
	}
	if (!SpawnDefinition->CampTable)
	{
		return;
	}
	TArray<FASZoneCampRow*> Rows;
	SpawnDefinition->CampTable->GetAllRows(TEXT("ZoneSpawnCamps"), Rows);
	const double Now = GetWorld()->GetTimeSeconds();
	for (const FASZoneCampRow* Row : Rows)
	{
		FCamp* Camp = Camps.Find(Row->CampId);
		if (Camp && !Camp->Anchors.IsEmpty())
		{
			Camp->Row = Row;
			if (!Camp->bScheduled && Camp->SpawnAt < 0.0 && !HasLivingMembers(Camp->Pack))
			{
				Camp->bScheduled = true;
				Camp->SpawnAt = Now + Row->FirstSpawnDelay;
			}
		}
	}
}

void UASZoneSpawnSubsystem::SpawnDueCamps()
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (auto& Pair : Camps)
	{
		FCamp& Camp = Pair.Value;
		AASMapZone* Zone = Camp.Zone.Get();
		if (Camp.SpawnAt < 0.0 || Now < Camp.SpawnAt || !Zone || !Camp.Row || HasLivingMembers(Camp.Pack))
		{
			continue;
		}
		if (Camp.Anchors.ContainsByPredicate([this](const FTransform& Anchor)
		{
			return IsSeen(Anchor.GetLocation());
		}))
		{
			continue;
		}
		int32 Danger;
		if (!GetZoneDanger(Zone->GetZoneId(), Danger))
		{
			Camp.SpawnAt = Now + Camp.Row->RespawnSeconds;
			continue;
		}
		const FASMonsterSpawnGroupDataRow* Group = Camp.PendingGroupIndex != INDEX_NONE
			? FindSpawnGroup(Camp.PendingGroupIndex, false) : nullptr;
		if (!Group)
		{
			Camp.PendingGroupIndex = INDEX_NONE;
			TArray<const FASZoneCampCandidate*> Candidates;
			TArray<float> Weights;
			for (const FASZoneCampCandidate& Candidate : Camp.Row->Candidates)
			{
				if (ASSpawnRules::IsDangerInRange(Danger, Candidate.MinDanger, Candidate.MaxDanger))
				{
					Candidates.Add(&Candidate);
					Weights.Add(Candidate.Weight);
				}
			}
			const int32 Selected = ASSpawnRules::PickWeightedIndex(Weights, Random);
			Group = Selected != INDEX_NONE
				? FindSpawnGroup(Candidates[Selected]->MonsterGroupIndex, false) : nullptr;
			if (!Group)
			{
				if (!Camp.bDataWarningLogged)
				{
					if (Selected == INDEX_NONE)
					{
						UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] CampId %d has no eligible candidate for danger %d."), Pair.Key, Danger);
					}
					else
					{
						UE_LOG(LogApocalypseSurvival, Warning, TEXT("[ZoneSpawn] CampId %d: MonsterSpawnGroupTable has no GroupIndex %d."),
							Pair.Key, Candidates[Selected]->MonsterGroupIndex);
					}
					Camp.bDataWarningLogged = true;
				}
				Camp.SpawnAt = Now + Camp.Row->RespawnSeconds;
				continue;
			}
		}
		const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
		if (GameState && GameState->GetCurrentPhase() == EGamePhase::Night
			&& Group->Units.ContainsByPredicate([](const FASMonsterSpawnGroupUnitEntry& Unit)
			{
				return Unit.SpawnBackend == EASMonsterSpawnBackend::Actor;
			}))
		{
			// 캠프 타이머는 밤에도 돈다. Actor가 든 무리는 예정 시각을 유지한 채 낮까지 기다린다.
			Camp.PendingGroupIndex = Group->GroupIndex;
			continue;
		}
		Camp.PendingGroupIndex = INDEX_NONE;
		Camp.Pack = SpawnUnits(MakeArrayView(Group->Units), Camp.Anchors, Zone->GetSpawnSettings(), EPackRole::Camp);
		Camp.Pack.Zone = Zone;
		if (Camp.Pack.Members.IsEmpty())
		{
			UE_LOG(LogApocalypseSurvival, Verbose, TEXT("[ZoneSpawn] CampId %d spawned no members; retrying after %.1fs."), Pair.Key, Camp.Row->RespawnSeconds);
		}
		Camp.SpawnAt = Camp.Pack.Members.IsEmpty() ? Now + Camp.Row->RespawnSeconds : -1.0;
	}
}

void UASZoneSpawnSubsystem::SettleCampDeaths()
{
	const AASGameState* GameState = GetWorld()->GetGameState<AASGameState>();
	SettleCampDeathsInternal(GameState && GameState->GetCurrentPhase() == EGamePhase::Night);
}

void UASZoneSpawnSubsystem::SettleCampDeathsInternal(bool bNight)
{
	if (!IsActive())
	{
		return;
	}
	AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>();
	for (auto& Pair : Camps)
	{
		FCamp& Camp = Pair.Value;
		int32 NewDeaths = 0;
		for (FPackMember& Member : Camp.Pack.Members)
		{
			FVector Location;
			if (!Member.bDeathHandled && !GetAliveMemberLocation(Member, Location))
			{
				// 사망 처리기와 같은 시점 기준으로 정산하도록, 아직 처리하지 않은 Mass 사망은 기다린다.
				if (IsMassDeathPending(Member))
				{
					continue;
				}
				Member.bDeathHandled = true;
				++NewDeaths;
				if (bNight && GameMode)
				{
					GameMode->ReportWaveSpawned(1);
				}
			}
		}
		if (NewDeaths > 0 && !HasLivingMembers(Camp.Pack) && bRunning && Camp.Row)
		{
			// Mass만으로 된 캠프는 밤에도 재등장하고, Actor가 든 무리는 같은 예정 시각으로 낮을 기다린다.
			Camp.SpawnAt = GetWorld()->GetTimeSeconds() + Camp.Row->RespawnSeconds;
		}
	}
}
