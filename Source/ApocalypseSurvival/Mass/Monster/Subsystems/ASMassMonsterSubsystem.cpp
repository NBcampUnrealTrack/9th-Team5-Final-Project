#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"

#include "ApocalypseSurvival.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionDefinition.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MassCommonFragments.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntityTemplate.h"
#include "MassReplicationFragments.h"
#include "MassSpawnLocationProcessor.h"
#include "MassSpawnerSubsystem.h"
#include "MassSpawnerTypes.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Element/ASMassElementStatusFragment.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterChargeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterSummonFragments.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Combat/ASCombatDiagnostics.h"
#include "Core/Combat/ASCombatImpactSettings.h"
#include "Core/Combat/ASElementStatusLibrary.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Relics/ASRelicComponent.h"
#include "StructUtils/StructView.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterSubsystem)

namespace
{
	constexpr int32 MaxMassMonsterSpawnBatchSize = 10000;

	void QueueModuleHitEvents(UWorld* World, AActor* Instigator, int32 Count, float Damage)
	{
		if (!World || !Instigator || Count <= 0) return;
		World->GetTimerManager().SetTimerForNextTick([WeakInstigator = TWeakObjectPtr<AActor>(Instigator), Count, Damage]()
		{
			if (!WeakInstigator.IsValid()) return;
			for (int32 Index = 0; Index < Count; ++Index)
				ASCombatEvents::ReportDamageDealt(WeakInstigator.Get(), nullptr, Damage);
		});
	}

	void ReportMassDamageNumber(UWorld* World, const AActor* Instigator, FMassEntityManager& EntityManager,
		const FMassEntityHandle Target, const FVector& Position, const float HitRadius, const float Damage,
		const bool bPlayerDamageRevealed, const bool bEnvironmentalDamageNumber)
	{
		// 낙뢰 피해는 공격자가 없어도 기존 Mass 가시성 규칙으로 숫자를 표시한다.
		if (!Instigator && !bEnvironmentalDamageNumber)
		{
			return;
		}
		const FASMassMonsterCombatFragment* Combat = EntityManager.GetFragmentDataPtr<FASMassMonsterCombatFragment>(Target);
		const bool bCombatRevealed = bPlayerDamageRevealed
			|| (Combat && Combat->AttackState != EASMassMonsterAttackState::Ready);
		ASCombatEvents::ReportMonsterDamageNumber(World, Instigator, Target, Position, HitRadius * 2.0f, Damage,
			bCombatRevealed, bEnvironmentalDamageNumber);
	}

	void PlayNonlethalDamageAudio(UWorld* World, FASMassMonsterHealthFragment& Health,
		const FASMassMonsterConfigFragment& Config, const FVector& Location)
	{
		const UASMassMonsterAudioProfile* Profile = Config.AudioProfile.Get();
		if (Health.CurrentHealth > 0.0f && Profile && !(Health.bIncapacitated && Profile->DownedSound))
		{
			++Health.AudioHitSequence;
			Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::Hit, Location);
		}
	}

	float GetPlayerDamageRevealSeconds(UWorld* World)
	{
		const UASVisionWorldSubsystem* VisionSubsystem = UASVisionWorldSubsystem::Get(World);
		const AASFogOfWarManager* FogManager = VisionSubsystem ? VisionSubsystem->GetFogOfWarManager() : nullptr;
		const UASVisionDefinition* VisionDefinition = FogManager ? FogManager->GetVisionDefinition() : nullptr;
		return VisionDefinition
			? VisionDefinition->Settings.AttackRevealSeconds
			: FASVisionSettings().AttackRevealSeconds;
	}

	bool FindDamageInstigatorSnapshot(UWorld* World, const AActor* DamageInstigator,
		FASTargetSnapshot& OutSnapshot)
	{
		OutSnapshot = FASTargetSnapshot();
		const UASMonsterTargetSubsystem* TargetSubsystem = World
			? World->GetSubsystem<UASMonsterTargetSubsystem>()
			: nullptr;
		if (!TargetSubsystem)
		{
			return false;
		}

		const FASTargetHandle Handle = TargetSubsystem->FindTargetForActor(DamageInstigator);
		return TargetSubsystem->ResolveTarget(Handle, OutSnapshot)
			&& OutSnapshot.bAlive
			&& ASHasAllTargetCapabilities(OutSnapshot.Capabilities, EASMonsterTargetCapability::ThreatSource);
	}
}

bool UASMassMonsterSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

void UASMassMonsterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UMassSpawnerSubsystem>();
	SpawnerSubsystem = GetWorld() ? GetWorld()->GetSubsystem<UMassSpawnerSubsystem>() : nullptr;
}

void UASMassMonsterSubsystem::Deinitialize()
{
	// UMassSpawnerSubsystem의 Entity Manager가 먼저 Deinitialize될 수 있다.
	// 월드 종료 시에는 Mass가 전체 Entity 저장소를 정리하므로 Handle만 폐기한다.
	ManagedEntities.Reset();
	QueuedMonsterSpawnRequests.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(QueuedMonsterSpawnFlushTimerHandle);
		World->GetTimerManager().ClearTimer(FinalBossPurgeTimerHandle);
	}
	FinalBossPurgeEntries.Reset();
	bQueuedMonsterSpawnFlushScheduled = false;
	SpawnerSubsystem = nullptr;
	Super::Deinitialize();
}

bool UASMassMonsterSubsystem::QueueMonsterSpawns(UMassEntityConfigAsset* EntityConfig,
	const TConstArrayView<FTransform> SpawnTransforms,
	const EASMassMonsterWorldBehavior WorldBehavior,
	const FASTargetHandle InitialPrimaryTarget,
	const FVector& InitialTargetLocation,
	const bool bCountTowardWave)
{
	UWorld* World = GetWorld();
	const AASGameState* State = World ? World->GetGameState<AASGameState>() : nullptr;
	if (bFinalBossPurgeActive || (State && State->IsGameEnded())) return false;
	if (!World || World->GetNetMode() == NM_Client || !IsValid(EntityConfig) || SpawnTransforms.IsEmpty()
		|| SpawnTransforms.Num() > MaxMassMonsterSpawnBatchSize)
	{
		return false;
	}

	FQueuedMonsterSpawnRequest& Request = QueuedMonsterSpawnRequests.AddDefaulted_GetRef();
	Request.EntityConfig = EntityConfig;
	Request.SpawnTransforms.Append(SpawnTransforms);
	Request.WorldBehavior = WorldBehavior;
	Request.InitialPrimaryTarget = InitialPrimaryTarget;
	Request.InitialTargetLocation = InitialTargetLocation;
	Request.bCountTowardWave = bCountTowardWave;
	ScheduleQueuedMonsterSpawnFlush();
	return true;
}

FASMassMonsterSpawnResult UASMassMonsterSubsystem::SpawnMonstersAtTransforms(
	UMassEntityConfigAsset* EntityConfig,
	const TArray<FTransform>& SpawnTransforms,
	const EASMassMonsterWorldBehavior WorldBehavior)
{
	FASMassMonsterSpawnResult Result;
	if (!IsValid(EntityConfig))
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidEntityConfig;
		Result.RequestedCount = SpawnTransforms.Num();
		Result.ErrorMessage = TEXT("A valid Mass Entity Config is required.");
		return Result;
	}

	TArray<FMassEntityHandle> SpawnedEntities;
	return SpawnMonsters(*EntityConfig, SpawnTransforms, WorldBehavior, SpawnedEntities);
}

FASMassMonsterSpawnResult UASMassMonsterSubsystem::SpawnMonsters(
	UMassEntityConfigAsset& EntityConfig,
	const TConstArrayView<FTransform> SpawnTransforms,
	const EASMassMonsterWorldBehavior WorldBehavior,
	TArray<FMassEntityHandle>& OutEntities,
	const TConstArrayView<uint32> AudioSpawnGroupIds)
{
	FASMassMonsterSpawnResult Result;
	Result.RequestedCount = SpawnTransforms.Num();
	OutEntities.Reset();
	if (!AudioSpawnGroupIds.IsEmpty() && AudioSpawnGroupIds.Num() != SpawnTransforms.Num())
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidRequest;
		Result.ErrorMessage = TEXT("Each spawn transform needs a matching audio spawn group entry.");
		return Result;
	}
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	if (bFinalBossPurgeActive)
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidRequest;
		Result.ErrorMessage = TEXT("The final boss purge is active.");
		return Result;
	}
	if (State && State->IsGameEnded())
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidRequest;
		Result.ErrorMessage = TEXT("The game has ended.");
		return Result;
	}

	FString MutationError;
	if (!CanMutateEntities(MutationError))
	{
		const UWorld* World = GetWorld();
		Result.Status = World && World->GetNetMode() == NM_Client
			? EASMassMonsterSpawnStatus::NotAuthority
			: EASMassMonsterSpawnStatus::MassUnavailable;
		Result.ErrorMessage = MoveTemp(MutationError);
		return Result;
	}

	if (bMutationInProgress || SpawnTransforms.IsEmpty()
		|| SpawnTransforms.Num() > MaxMassMonsterSpawnBatchSize)
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidRequest;
		Result.ErrorMessage = FString::Printf(
			TEXT("Provide 1..%d transforms and do not start a nested Mass monster mutation."),
			MaxMassMonsterSpawnBatchSize);
		return Result;
	}

	for (const FTransform& Transform : SpawnTransforms)
	{
		if (Transform.ContainsNaN())
		{
			Result.Status = EASMassMonsterSpawnStatus::InvalidRequest;
			Result.ErrorMessage = TEXT("A spawn transform contains non-finite values.");
			return Result;
		}
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();

	const FMassEntityTemplate& EntityTemplate = EntityConfig.GetOrCreateEntityTemplate(*GetWorld());
	const FMassElementBitSet& Elements = EntityTemplate.GetCompositionDescriptor().GetElementsBitSet();
	if (!EntityTemplate.IsValid()
		|| !Elements.Contains<FTransformFragment>()
		|| !Elements.Contains<FASMassMonsterHomeFragment>()
		|| !Elements.Contains<FASMassMonsterBehaviorFragment>())
	{
		Result.Status = EASMassMonsterSpawnStatus::InvalidEntityConfig;
		Result.ErrorMessage = TEXT("The Mass Entity Config must contain AS Mass Monster Trait and its required fragments.");
		return Result;
	}

	FMassTransformsSpawnData SpawnData;
	SpawnData.Transforms.Append(SpawnTransforms);
	SpawnData.bRandomize = false;

	TArray<FMassEntityHandle> SpawnedEntities;
	TSharedPtr<FMassEntityManager::FEntityCreationContext> CreationContext = SpawnerSubsystem->SpawnEntities(
		EntityTemplate.GetTemplateID(),
		static_cast<uint32>(SpawnTransforms.Num()),
		FConstStructView::Make(SpawnData),
		UMassSpawnLocationProcessor::StaticClass(),
		SpawnedEntities);

	if (SpawnedEntities.Num() != SpawnTransforms.Num())
	{
		if (!SpawnedEntities.IsEmpty())
		{
			CreationContext.Reset();
			SpawnerSubsystem->DestroyEntities(SpawnedEntities);
		}
		Result.Status = EASMassMonsterSpawnStatus::SpawnFailed;
		Result.SpawnedCount = 0;
		Result.ErrorMessage = FString::Printf(TEXT("Mass spawned %d/%d requested monsters."),
			SpawnedEntities.Num(), SpawnTransforms.Num());
		return Result;
	}

	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	const auto* Config = EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(SpawnedEntities[0]);
	const bool bGroupMovement = Config && Config->AudioProfile && Config->AudioProfile->bOneMovementSoundPerSpawnGroup;
	const uint32 BatchGroupId = bGroupMovement && AudioSpawnGroupIds.IsEmpty() ? ReserveAudioSpawnGroupId() : 0;
	for (int32 Index = 0; Index < SpawnedEntities.Num(); ++Index)
	{
		const FMassEntityHandle Entity = SpawnedEntities[Index];
		FASMassMonsterHomeFragment& Home = EntityManager.GetFragmentDataChecked<FASMassMonsterHomeFragment>(Entity);
		Home.HomeLocation = SpawnTransforms[Index].GetLocation();

		FASMassMonsterBehaviorFragment& Behavior =
			EntityManager.GetFragmentDataChecked<FASMassMonsterBehaviorFragment>(Entity);
		Behavior.State = EASMassMonsterState::Idle;
		Behavior.WorldBehavior = WorldBehavior;
		if (FASMassMonsterMovementAudioFragment* Audio = EntityManager.GetFragmentDataPtr<FASMassMonsterMovementAudioFragment>(Entity))
		{
			Audio->SpawnGroupId = bGroupMovement && !AudioSpawnGroupIds.IsEmpty() ? AudioSpawnGroupIds[Index] : BatchGroupId;
		}
	}

	ManagedEntities.Append(SpawnedEntities);
	OutEntities = SpawnedEntities;
	Result.Status = EASMassMonsterSpawnStatus::Success;
	Result.SpawnedCount = SpawnedEntities.Num();
	CreationContext.Reset();
	return Result;
}

uint32 UASMassMonsterSubsystem::ReserveAudioSpawnGroupId()
{
	LastAudioSpawnGroupId = LastAudioSpawnGroupId % MAX_uint32 + 1;
	return LastAudioSpawnGroupId;
}

void UASMassMonsterSubsystem::ScheduleQueuedMonsterSpawnFlush()
{
	if (bQueuedMonsterSpawnFlushScheduled)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bQueuedMonsterSpawnFlushScheduled = true;
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(
		this, &UASMassMonsterSubsystem::FlushQueuedMonsterSpawns));
}

void UASMassMonsterSubsystem::FlushQueuedMonsterSpawns()
{
	bQueuedMonsterSpawnFlushScheduled = false;
	if (bFinalBossPurgeActive)
	{
		QueuedMonsterSpawnRequests.Reset();
		return;
	}
	if (QueuedMonsterSpawnRequests.IsEmpty())
	{
		return;
	}

	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress)
	{
		// 현재 프레임의 Mass 처리와 겹친 경우만 다음 프레임으로 미룬다.
		ScheduleQueuedMonsterSpawnFlush();
		return;
	}

	TArray<FQueuedMonsterSpawnRequest> Requests = MoveTemp(QueuedMonsterSpawnRequests);
	QueuedMonsterSpawnRequests.Reset();
	for (FQueuedMonsterSpawnRequest& Request : Requests)
	{
		UMassEntityConfigAsset* EntityConfig = Request.EntityConfig.Get();
		if (!IsValid(EntityConfig) || Request.SpawnTransforms.IsEmpty())
		{
			continue;
		}

		TArray<FMassEntityHandle> SpawnedEntities;
		const FASMassMonsterSpawnResult Result = SpawnMonsters(*EntityConfig, Request.SpawnTransforms,
			Request.WorldBehavior, SpawnedEntities);
		if (!Result.IsSuccess() || Result.SpawnedCount <= 0)
		{
			continue;
		}

		ConfigureInitialTargets(SpawnedEntities, Request.InitialPrimaryTarget, Request.InitialTargetLocation);
		if (Request.bCountTowardWave)
		{
			if (AASGameMode* GameMode = GetWorld()->GetAuthGameMode<AASGameMode>())
			{
				GameMode->ReportWaveSpawned(Result.SpawnedCount);
			}
		}
	}
}

void UASMassMonsterSubsystem::BeginFinalBossPurge(const float MaxDelay)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || bFinalBossPurgeActive)
	{
		return;
	}

	bFinalBossPurgeActive = true;
	QueuedMonsterSpawnRequests.Reset();
	World->GetTimerManager().ClearTimer(QueuedMonsterSpawnFlushTimerHandle);
	bQueuedMonsterSpawnFlushScheduled = false;

	FString MutationError;
	if (!CanMutateEntities(MutationError))
	{
		UE_LOG(LogTemp, Warning, TEXT("[MassMonster] Could not start final boss purge: %s"), *MutationError);
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, MaxDelay]()
		{
			bFinalBossPurgeActive = false;
			BeginFinalBossPurge(MaxDelay);
		}));
		return;
	}

	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	FinalBossPurgeEntries.Reset();
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}
		FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		FASMassMonsterBehaviorFragment* Behavior = EntityManager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Entity);
		if (!Health || !Behavior || Health->CurrentHealth <= 0.0f || Health->bDeathTimerStarted)
		{
			continue;
		}

		Health->bFinalBossPurgePending = true;
		Health->bIncapacitated = true;
		Behavior->State = EASMassMonsterState::Idle;
		if (FASMassMonsterTargetFragment* Target = EntityManager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Entity))
		{
			Target->Reset();
		}
		if (FASMassMonsterCombatFragment* Combat = EntityManager.GetFragmentDataPtr<FASMassMonsterCombatFragment>(Entity))
		{
			Combat->AttackState = EASMassMonsterAttackState::Ready;
		}

		FFinalBossPurgeEntry& Entry = FinalBossPurgeEntries.AddDefaulted_GetRef();
		Entry.Entity = Entity;
		Entry.RemainingDelay = FMath::Clamp(FMath::FRand(), 0.0f, 1.0f) * FMath::Max(0.0f, FMath::IsFinite(MaxDelay) ? MaxDelay : 0.0f);
		if (Entry.RemainingDelay <= 0.0f)
		{
			Health->CurrentHealth = 0.0f;
			FinalBossPurgeEntries.Pop(EAllowShrinking::No);
		}
	}

	if (!FinalBossPurgeEntries.IsEmpty())
	{
		World->GetTimerManager().SetTimer(FinalBossPurgeTimerHandle, this,
			&UASMassMonsterSubsystem::TickFinalBossPurge, 0.01f, true);
	}
}

void UASMassMonsterSubsystem::TickFinalBossPurge()
{
	if (FinalBossPurgeEntries.IsEmpty())
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FinalBossPurgeTimerHandle);
		return;
	}

	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress)
	{
		return;
	}

	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	const float DeltaSeconds = 0.01f;
	for (int32 Index = FinalBossPurgeEntries.Num() - 1; Index >= 0; --Index)
	{
		FFinalBossPurgeEntry& Entry = FinalBossPurgeEntries[Index];
		if (!EntityManager.IsEntityValid(Entry.Entity))
		{
			FinalBossPurgeEntries.RemoveAtSwap(Index, 1, EAllowShrinking::No);
			continue;
		}

		Entry.RemainingDelay -= DeltaSeconds;
		if (Entry.RemainingDelay > 0.0f)
		{
			continue;
		}

		if (FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entry.Entity))
		{
			Health->CurrentHealth = 0.0f;
		}
		FinalBossPurgeEntries.RemoveAtSwap(Index, 1, EAllowShrinking::No);
	}

	if (FinalBossPurgeEntries.IsEmpty())
	{
		if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(FinalBossPurgeTimerHandle);
	}
}

void UASMassMonsterSubsystem::ConfigureInitialTargets(const TConstArrayView<FMassEntityHandle> Entities,
	const FASTargetHandle PrimaryTarget, const FVector& TargetLocation)
{
	if (!SpawnerSubsystem || !PrimaryTarget.IsValid())
	{
		return;
	}

	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	for (const FMassEntityHandle Entity : Entities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		if (FASMassMonsterTargetFragment* Target = EntityManager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Entity))
		{
			Target->PrimaryTarget = PrimaryTarget;
			Target->bHasAcquiredTarget = true;
			Target->CachedPrimaryTargetLocation = TargetLocation;
			if (const FASMassMonsterConfigFragment* Config =
				EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity))
			{
				Target->TargetLockTimeRemaining = Config->MinTargetLockSeconds;
			}
			Target->RefreshTimeRemaining = 0.0f;
		}
	}
}

int32 UASMassMonsterSubsystem::ConfigureMonsterHomes(
	const TConstArrayView<FMassEntityHandle> Entities,
	const FASMassMonsterHomeSettings& HomeSettings)
{
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress || Entities.IsEmpty())
	{
		return 0;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	TSet<FMassEntityHandle> ManagedEntitySet;
	ManagedEntitySet.Reserve(ManagedEntities.Num());
	for (const FMassEntityHandle ManagedEntity : ManagedEntities)
	{
		ManagedEntitySet.Add(ManagedEntity);
	}
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	int32 ConfiguredCount = 0;
	for (const FMassEntityHandle Entity : Entities)
	{
		if (!ManagedEntitySet.Contains(Entity) || !EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		FASMassMonsterHomeFragment* Home = EntityManager.GetFragmentDataPtr<FASMassMonsterHomeFragment>(Entity);
		if (!Home)
		{
			continue;
		}

		Home->LeashRadius = FMath::Max(0.0f, HomeSettings.LeashRadius);
		Home->ReturnAcceptanceRadius = FMath::Max(1.0f, HomeSettings.ReturnAcceptanceRadius);
		Home->DetectionRadius = FMath::Max(0.0f, HomeSettings.DetectionRadius);
		Home->LoseTargetRadius = FMath::Max(Home->DetectionRadius, HomeSettings.LoseTargetRadius);
		Home->ReturnHealthPercentPerSecond = FMath::Max(0.0f, HomeSettings.ReturnHealthPercentPerSecond);
		Home->ReturnMoveSpeedMultiplier = FMath::Max(1.0f, HomeSettings.ReturnMoveSpeedMultiplier);
		++ConfiguredCount;
	}
	return ConfiguredCount;
}

int32 UASMassMonsterSubsystem::SetManagedMonsterWorldBehavior(
	const EASMassMonsterWorldBehavior WorldBehavior)
{
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress)
	{
		return 0;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	int32 UpdatedCount = 0;
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		FASMassMonsterBehaviorFragment* Behavior = EntityManager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Behavior)
		{
			continue;
		}

		Behavior->WorldBehavior = WorldBehavior;
		++UpdatedCount;
	}
	return UpdatedCount;
}

int32 UASMassMonsterSubsystem::SetMonstersWorldBehavior(
	const TConstArrayView<FMassEntityHandle> Entities,
	const EASMassMonsterWorldBehavior WorldBehavior)
{
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress || Entities.IsEmpty())
	{
		return 0;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	TSet<FMassEntityHandle> RequestedEntities;
	RequestedEntities.Reserve(Entities.Num());
	for (const FMassEntityHandle Entity : Entities)
	{
		RequestedEntities.Add(Entity);
	}
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	int32 UpdatedCount = 0;
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!RequestedEntities.Contains(Entity) || !EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		FASMassMonsterBehaviorFragment* Behavior = EntityManager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Behavior)
		{
			continue;
		}

		Behavior->WorldBehavior = WorldBehavior;
		++UpdatedCount;
	}
	return UpdatedCount;
}

bool UASMassMonsterSubsystem::DestroyMonster(const FMassEntityHandle Entity)
{
	return DestroyMonsters(MakeArrayView(&Entity, 1)) == 1;
}

int32 UASMassMonsterSubsystem::DestroyMonsters(const TConstArrayView<FMassEntityHandle> Entities)
{
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress || Entities.IsEmpty())
	{
		return 0;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();

	TSet<FMassEntityHandle> RequestedEntities;
	RequestedEntities.Reserve(Entities.Num());
	for (const FMassEntityHandle Entity : Entities)
	{
		RequestedEntities.Add(Entity);
	}
	TArray<FMassEntityHandle> EntitiesToDestroy;
	for (int32 Index = ManagedEntities.Num() - 1; Index >= 0; --Index)
	{
		if (RequestedEntities.Contains(ManagedEntities[Index]))
		{
			EntitiesToDestroy.Add(ManagedEntities[Index]);
			ManagedEntities.RemoveAtSwap(Index, 1, EAllowShrinking::No);
		}
	}

	if (!EntitiesToDestroy.IsEmpty())
	{
		SpawnerSubsystem->DestroyEntities(EntitiesToDestroy);
	}
	return EntitiesToDestroy.Num();
}

void UASMassMonsterSubsystem::DestroyAllManagedMonsters()
{
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress)
	{
		return;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	if (!ManagedEntities.IsEmpty())
	{
		SpawnerSubsystem->DestroyEntities(ManagedEntities);
		ManagedEntities.Reset();
	}
}

int32 UASMassMonsterSubsystem::GetManagedMonsterCount() const
{
	if (!SpawnerSubsystem)
	{
		return 0;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	int32 Count = 0;
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		Count += EntityManager.IsEntityValid(Entity) ? 1 : 0;
	}
	return Count;
}

int32 UASMassMonsterSubsystem::GetAliveManagedMonsterCount() const
{
	if (!SpawnerSubsystem)
	{
		return 0;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	int32 Count = 0;
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		Count += Health && Health->CurrentHealth > 0.0f ? 1 : 0;
	}
	return Count;
}

bool UASMassMonsterSubsystem::FindBestAliveMonsterTarget(
	const FVector& SearchOrigin,
	const float SearchRadius,
	const FVector& PreferredLocation,
	uint64& OutTargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutTargetId = 0;
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;
	if (!SpawnerSubsystem || SearchRadius < 0.0f)
	{
		return false;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	float BestPreferredDistanceSquared = TNumericLimits<float>::Max();
	float BestOriginDistanceSquared = TNumericLimits<float>::Max();
	FMassEntityHandle BestEntity;

	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
		{
			continue;
		}

		const FVector Location = Transform->GetTransform().GetLocation();
		const float HitRadius = FMath::Max(0.0f, Config->HitRadius);
		const float OriginDistanceSquared = FVector::DistSquared2D(SearchOrigin, Location);
		if (OriginDistanceSquared > FMath::Square(SearchRadius + HitRadius))
		{
			continue;
		}

		const float PreferredDistanceSquared = FVector::DistSquared2D(PreferredLocation, Location);
		if (PreferredDistanceSquared > BestPreferredDistanceSquared
			|| (FMath::IsNearlyEqual(PreferredDistanceSquared, BestPreferredDistanceSquared)
				&& OriginDistanceSquared >= BestOriginDistanceSquared))
		{
			continue;
		}

		BestEntity = Entity;
		BestPreferredDistanceSquared = PreferredDistanceSquared;
		BestOriginDistanceSquared = OriginDistanceSquared;
		OutLocation = Location;
		OutHitRadius = HitRadius;
	}

	if (!BestEntity.IsSet())
	{
		return false;
	}

	OutTargetId = BestEntity.AsNumber();
	return true;
}

void UASMassMonsterSubsystem::FindAliveMonsterTargetsAlongSegment(
	const FVector& Start, const FVector& End, const float SweepRadius,
	TArray<FASMassMonsterTargetSnapshot>& OutTargets) const
{
	OutTargets.Reset();
	if (!SpawnerSubsystem || SweepRadius < 0.0f)
	{
		return;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	const FVector Start2D(Start.X, Start.Y, 0.0f);
	const FVector End2D(End.X, End.Y, 0.0f);
	const FVector Segment = End2D - Start2D;
	const float SegmentLengthSquared = Segment.SizeSquared();
	const float SafeSweepRadius = FMath::Max(0.0f, SweepRadius);

	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
		{
			continue;
		}

		const FVector Location = Transform->GetTransform().GetLocation();
		const FVector Location2D(Location.X, Location.Y, 0.0f);
		const float HitRadius = FMath::Max(0.0f, Config->HitRadius);
		if (FMath::PointDistToSegmentSquared(Location2D, Start2D, End2D)
			> FMath::Square(SafeSweepRadius + HitRadius))
		{
			continue;
		}

		FASMassMonsterTargetSnapshot& Snapshot = OutTargets.AddDefaulted_GetRef();
		Snapshot.TargetId = Entity.AsNumber();
		Snapshot.Location = Location;
		Snapshot.HitRadius = HitRadius;
		Snapshot.AudioProfile = Config->AudioProfile.Get();
		Snapshot.SortKey = SegmentLengthSquared > SMALL_NUMBER
			? FMath::Clamp(FVector::DotProduct(Location2D - Start2D, Segment) / SegmentLengthSquared, 0.0f, 1.0f)
			: 0.0f;
		if (const FMassNetworkIDFragment* NetworkId =
			EntityManager.GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
			NetworkId && NetworkId->NetID.IsValid())
		{
			Snapshot.NetworkId = NetworkId->NetID.GetValue();
		}
	}

	OutTargets.Sort([](const FASMassMonsterTargetSnapshot& Left, const FASMassMonsterTargetSnapshot& Right)
	{
		return Left.SortKey < Right.SortKey;
	});
}

bool UASMassMonsterSubsystem::GetAliveMonsterTarget(
	const uint64 TargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;
	if (!SpawnerSubsystem || TargetId == 0)
	{
		return false;
	}

	const FMassEntityHandle Entity = FMassEntityHandle::FromNumber(TargetId);
	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	if (!EntityManager.IsEntityValid(Entity) || !ManagedEntities.Contains(Entity))
	{
		return false;
	}

	const FASMassMonsterHealthFragment* Health =
		EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
	const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
	const FASMassMonsterConfigFragment* Config =
		EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
	if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
	{
		return false;
	}

	OutLocation = Transform->GetTransform().GetLocation();
	OutHitRadius = FMath::Max(0.0f, Config->HitRadius);
	return true;
}

bool UASMassMonsterSubsystem::GetAliveMonsterTargetByNetworkId(
	const uint32 MassNetworkId,
	uint64& OutTargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutTargetId = 0;
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;
	if (!SpawnerSubsystem || MassNetworkId == 0)
	{
		return false;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FMassNetworkIDFragment* NetworkId =
			EntityManager.GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
		if (!NetworkId || !NetworkId->NetID.IsValid()
			|| NetworkId->NetID.GetValue() != MassNetworkId)
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
		{
			return false;
		}

		OutTargetId = Entity.AsNumber();
		OutLocation = Transform->GetTransform().GetLocation();
		OutHitRadius = FMath::Max(0.0f, Config->HitRadius);
		return true;
	}

	return false;
}

void UASMassMonsterSubsystem::ApplyImpactReactionToMonster(
	FMassEntityManager& EntityManager,
	const FMassEntityHandle Entity,
	const FASMassMonsterConfigFragment& Config,
	const FASCombatImpactContext& ImpactContext,
	const double CurrentTimeSeconds)
{
	FASMassMonsterHitReactionFragment* HitReaction =
		EntityManager.GetFragmentDataPtr<FASMassMonsterHitReactionFragment>(Entity);
	FASMassMonsterCombatFragment* Combat =
		EntityManager.GetFragmentDataPtr<FASMassMonsterCombatFragment>(Entity);
	const UASCombatImpactSettings* ImpactSettings = GetDefault<UASCombatImpactSettings>();
	if (!HitReaction || !Combat || !ImpactSettings)
	{
		return;
	}

	EASResolvedHitReaction Reaction = ImpactSettings->ResolveMonsterReaction(
		ImpactContext.Preset, Config.StaggerResistance);
	float Duration = ImpactSettings->GetMonsterReactionDuration(Reaction);
	FASMassElementStatusFragment* Status = Config.StaggerResistance == EASStaggerResistance::Normal
		&& ImpactContext.AmmoControl.Kind == EASAmmoControlKind::Stun
		? EntityManager.GetFragmentDataPtr<FASMassElementStatusFragment>(Entity) : nullptr;
	const bool bAmmoStun = Status && ImpactContext.AmmoControl.RollStun(
		CurrentTimeSeconds, Status->NextAmmoStunTimeSeconds);
	if (bAmmoStun)
	{
		if (Reaction != EASResolvedHitReaction::Knockdown) Reaction = EASResolvedHitReaction::StrongStagger;
		Duration = FMath::Max(Duration, ImpactContext.AmmoControl.Duration);
	}
	if (Reaction != EASResolvedHitReaction::WeakStagger
		&& Reaction != EASResolvedHitReaction::StrongStagger
		&& Reaction != EASResolvedHitReaction::Knockdown)
	{
		return;
	}

	if (!bAmmoStun && ImpactContext.Preset == EASImpactPreset::Rapid)
	{
		if (CurrentTimeSeconds < HitReaction->NextRapidReactionTimeSeconds)
		{
			return;
		}
		HitReaction->NextRapidReactionTimeSeconds = CurrentTimeSeconds
			+ ImpactSettings->RapidReapplyInterval;
	}

	const double ReactionEndTime = CurrentTimeSeconds + Duration;
	if (ReactionEndTime <= CurrentTimeSeconds)
	{
		return;
	}

	const bool bWasControlActive = HitReaction->IsControlActive(CurrentTimeSeconds);
	HitReaction->ReactionEndTimeSeconds = FMath::Max(HitReaction->ReactionEndTimeSeconds, ReactionEndTime);
	if (bAmmoStun)
	{
		Status->NextAmmoStunTimeSeconds = HitReaction->ReactionEndTimeSeconds
			+ FMath::Max(0.0f, ImpactContext.AmmoControl.StunReapplyCooldown);
	}
	if (!bWasControlActive
		|| static_cast<uint8>(Reaction) >= static_cast<uint8>(HitReaction->Reaction))
	{
		HitReaction->Reaction = Reaction;
	}
	++HitReaction->ReactionSequence;

	// 진행 중인 패턴은 즉시 끝내고, 반응 종료 뒤에 AI가 현재 상황을 다시 판단하게 한다.
	Combat->AttackState = EASMassMonsterAttackState::Ready;
	Combat->PhaseEndTimeSeconds = 0.0;
	if (FASMassMonsterMeleeRuntimeFragment* MeleeRuntime =
		EntityManager.GetFragmentDataPtr<FASMassMonsterMeleeRuntimeFragment>(Entity))
	{
		MeleeRuntime->LockedTarget = FASTargetHandle();
	}
	if (FASMassMonsterChargeRuntimeFragment* ChargeRuntime =
		EntityManager.GetFragmentDataPtr<FASMassMonsterChargeRuntimeFragment>(Entity))
	{
		ChargeRuntime->Trajectory = {};
	}
	if (FASMassMonsterSummonRuntimeFragment* SummonRuntime =
		EntityManager.GetFragmentDataPtr<FASMassMonsterSummonRuntimeFragment>(Entity))
	{
		SummonRuntime->LockedTarget = FASTargetHandle();
	}
}

int32 UASMassMonsterSubsystem::ApplyDamageInRadius(
	const FVector& Center,
	const float Radius,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets)
{
	return ApplyDamageInRadiusWithImpact(Center, Radius, Damage, DamageInstigator, MaxTargets,
		FASCombatImpactContext());
}

int32 UASMassMonsterSubsystem::ApplyDamageInRadiusWithImpact(
	const FVector& Center,
	const float Radius,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets,
	const FASCombatImpactContext& ImpactContext,
	const uint64 ExcludedTargetId)
{
	const float SafeRadius = FMath::Max(0.0f, Radius);
	return ApplyDamageToMatchingMonsters(Damage, DamageInstigator, MaxTargets, ImpactContext,
		[Center, SafeRadius, ExcludedTargetId](FMassEntityHandle Entity, const FVector& Location,
			const FASMassMonsterConfigFragment& Config)
		{
			return Entity.AsNumber() != ExcludedTargetId
				&& FVector::DistSquared2D(Center, Location) <= FMath::Square(SafeRadius + Config.HitRadius);
		});
}

int32 UASMassMonsterSubsystem::ApplyDamageToTarget(
	const uint64 TargetId,
	const float Damage,
	AActor* DamageInstigator,
	const FASCombatImpactContext& ImpactContext)
{
	if (TargetId == 0)
	{
		return 0;
	}

	const FMassEntityHandle RequestedEntity = FMassEntityHandle::FromNumber(TargetId);
	return ApplyDamageToMatchingMonsters(Damage, DamageInstigator, 1, ImpactContext,
		[RequestedEntity](const FMassEntityHandle Entity, const FVector&,
			const FASMassMonsterConfigFragment&)
		{
			return Entity == RequestedEntity;
		});
}

bool UASMassMonsterSubsystem::ApplyImpactKnockbackToTarget(
	const uint64 TargetId, const FASCombatImpactContext& ImpactContext)
{
	if (TargetId == 0 || ImpactContext.KnockbackDistance <= 0.0f)
	{
		return false;
	}
	const FVector Direction = ImpactContext.HitDirection.GetSafeNormal2D();
	if (Direction.IsNearlyZero())
	{
		return false;
	}

	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress)
	{
		return false;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	const FMassEntityHandle Entity = FMassEntityHandle::FromNumber(TargetId);
	if (!EntityManager.IsEntityValid(Entity))
	{
		return false;
	}

	const FASMassMonsterHealthFragment* Health =
		EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
	const FASMassMonsterConfigFragment* Config =
		EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
	FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
	if (!Health || Health->CurrentHealth <= 0.0f || !Config || !Transform
		|| Config->StaggerResistance != EASStaggerResistance::Normal)
	{
		return false;
	}

	FTransform& MutableTransform = Transform->GetMutableTransform();
	MutableTransform.SetLocation(MutableTransform.GetLocation() + Direction * ImpactContext.KnockbackDistance);
	if (FASMassMonsterNavigationFragment* Navigation =
		EntityManager.GetFragmentDataPtr<FASMassMonsterNavigationFragment>(Entity))
	{
		Navigation->MovementStartFrame = MAX_uint64;
		Navigation->LastProgressLocation = MutableTransform.GetLocation();
		Navigation->bHasProgressSample = true;
		Navigation->StuckTimeSeconds = 0.0f;
	}
	return true;
}

int32 UASMassMonsterSubsystem::ApplyDamageInCone(
	const FVector& Center,
	const FVector& AimDirection,
	const float Radius,
	const float AngleDegrees,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets)
{
	return ApplyDamageInConeWithImpact(Center, AimDirection, Radius, AngleDegrees, Damage,
		DamageInstigator, MaxTargets, FASCombatImpactContext());
}

int32 UASMassMonsterSubsystem::ApplyDamageInConeWithImpact(
	const FVector& Center,
	const FVector& AimDirection,
	const float Radius,
	const float AngleDegrees,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets,
	const FASCombatImpactContext& ImpactContext)
{
	const float SafeRadius = FMath::Max(0.0f, Radius);
	const float SafeAngle = FMath::Clamp(AngleDegrees, 1.0f, 360.0f);
	const FVector SafeAim = AimDirection.GetSafeNormal2D();
	const float CosHalfAngle = FMath::Cos(FMath::DegreesToRadians(SafeAngle * 0.5f));
	return ApplyDamageToMatchingMonsters(Damage, DamageInstigator, MaxTargets, ImpactContext,
		[Center, SafeRadius, SafeAngle, SafeAim, CosHalfAngle](FMassEntityHandle,
			const FVector& Location, const FASMassMonsterConfigFragment& Config)
		{
			const FVector Offset = Location - Center;
			if (Offset.SizeSquared2D() > FMath::Square(SafeRadius + Config.HitRadius))
			{
				return false;
			}
			if (SafeAngle >= 360.0f || SafeAim.IsNearlyZero())
			{
				return true;
			}
			const FVector Direction = Offset.GetSafeNormal2D();
			return Direction.IsNearlyZero() || FVector::DotProduct(SafeAim, Direction) >= CosHalfAngle;
		});
}

int32 UASMassMonsterSubsystem::ApplyDamageAlongSegment(
	const FVector& Start,
	const FVector& End,
	const float SweepRadius,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets)
{
	return ApplyDamageAlongSegmentWithImpact(Start, End, SweepRadius, Damage, DamageInstigator, MaxTargets,
		FASCombatImpactContext());
}

int32 UASMassMonsterSubsystem::ApplyDamageAlongSegmentWithImpact(
	const FVector& Start,
	const FVector& End,
	const float SweepRadius,
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets,
	const FASCombatImpactContext& ImpactContext)
{
	const FVector Start2D(Start.X, Start.Y, 0.0f);
	const FVector End2D(End.X, End.Y, 0.0f);
	const float SafeSweepRadius = FMath::Max(0.0f, SweepRadius);
	return ApplyDamageToMatchingMonsters(Damage, DamageInstigator, MaxTargets, ImpactContext,
		[Start2D, End2D, SafeSweepRadius](FMassEntityHandle, const FVector& Location,
			const FASMassMonsterConfigFragment& Config)
		{
			const FVector Location2D(Location.X, Location.Y, 0.0f);
			return FMath::PointDistToSegmentSquared(Location2D, Start2D, End2D)
				<= FMath::Square(SafeSweepRadius + Config.HitRadius);
		});
}

int32 UASMassMonsterSubsystem::ApplyDamageAlongSegmentUnique(
	const FVector& Start,
	const FVector& End,
	const float SweepRadius,
	const float Damage,
	AActor* DamageInstigator,
	TSet<int32>& InOutHitEntityIndices,
	const int32 MaxTargets,
	const FASCombatImpactContext& ImpactContext)
{
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	if (State && State->IsGameEnded()) return 0;
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress || Damage <= 0.0f)
	{
		return 0;
	}

	struct FCandidate
	{
		FMassEntityHandle Entity;
		float SegmentAlpha = 0.0f;
		FVector Location = FVector::ZeroVector;
	};

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	const double CurrentTime = GetWorld()->GetTimeSeconds();
	const FVector Start2D(Start.X, Start.Y, 0.0f);
	const FVector End2D(End.X, End.Y, 0.0f);
	const FVector Segment = End2D - Start2D;
	const float SegmentSizeSquared = Segment.SizeSquared();
	const float SafeSweepRadius = FMath::Max(0.0f, SweepRadius);
	TArray<FCandidate> Candidates;

	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity) || InOutHitEntityIndices.Contains(Entity.Index))
		{
			continue;
		}

		const FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
		{
			continue;
		}

		const FVector Location2D = Transform->GetTransform().GetLocation() * FVector(1.0f, 1.0f, 0.0f);
		if (FMath::PointDistToSegmentSquared(Location2D, Start2D, End2D)
			> FMath::Square(SafeSweepRadius + Config->HitRadius))
		{
			continue;
		}

		FCandidate& Candidate = Candidates.AddDefaulted_GetRef();
		Candidate.Entity = Entity;
		Candidate.Location = Transform->GetTransform().GetLocation();
		Candidate.SegmentAlpha = SegmentSizeSquared > SMALL_NUMBER
			? FMath::Clamp(FVector::DotProduct(Location2D - Start2D, Segment) / SegmentSizeSquared, 0.0f, 1.0f)
			: 0.0f;
	}

	Candidates.Sort([](const FCandidate& Left, const FCandidate& Right)
	{
		return Left.SegmentAlpha < Right.SegmentAlpha;
	});

	FASTargetSnapshot InstigatorSnapshot;
	const bool bHasInstigatorSnapshot = FindDamageInstigatorSnapshot(GetWorld(), DamageInstigator, InstigatorSnapshot);
	const float RevealSeconds = GetPlayerDamageRevealSeconds(GetWorld());
	// 8·9번 유물(거리 배율)은 대상마다 거리가 달라 여기서 개별 적용한다.
	const UASRelicComponent* InstigatorRelics = UASRelicComponent::FindRelicComponent(DamageInstigator);
	const int32 RelicDebugLevel = InstigatorRelics ? UASRelicComponent::GetDebugLevel() : 0;
	int32 RelicBoostedHits = 0;
	float RelicMinMultiplier = 0.0f;
	float RelicMaxMultiplier = 0.0f;
	auto TrackRelicDistance = [&](const float Multiplier, const FVector& Location, const FString& Breakdown)
	{
		if (RelicDebugLevel <= 0 || FMath::IsNearlyEqual(Multiplier, 1.0f))
		{
			return;
		}
		RelicMinMultiplier = RelicBoostedHits == 0 ? Multiplier : FMath::Min(RelicMinMultiplier, Multiplier);
		RelicMaxMultiplier = RelicBoostedHits == 0 ? Multiplier : FMath::Max(RelicMaxMultiplier, Multiplier);
		++RelicBoostedHits;
		if (RelicDebugLevel >= 2)
		{
			InstigatorRelics->RelicLog(FString::Printf(TEXT("[피해-Mass 거리] %s: %.1f -> %.1f [%s]"),
				*Location.ToCompactString(), Damage, Damage * Multiplier, *Breakdown), FColor::Yellow);
		}
	};
	int32 DamagedCount = 0;
	for (const FCandidate& Candidate : Candidates)
	{
		if (MaxTargets > 0 && DamagedCount >= MaxTargets)
		{
			break;
		}

		FASMassMonsterHealthFragment* Health =
			EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Candidate.Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Candidate.Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Config)
		{
			continue;
		}

		// 유물 8·9번: 거리 배율
		FString RelicBreakdown;
		const float RelicDistanceMultiplier = InstigatorRelics
			? InstigatorRelics->GetDistanceDamageMultiplier(Candidate.Location, RelicDebugLevel > 0 ? &RelicBreakdown : nullptr) : 1.0f;
		TrackRelicDistance(RelicDistanceMultiplier, Candidate.Location, RelicBreakdown);

		// 속성: 약점 배율 × 표식 배율
		const UASCombatImpactSettings* ElementSettings = GetDefault<UASCombatImpactSettings>();
		const float WeaknessMultiplier = ElementSettings
			? ElementSettings->GetElementDamageMultiplier(ImpactContext.Element, Config->Element)
			: 1.0f;
		const float FinalDamage = Damage * RelicDistanceMultiplier * WeaknessMultiplier
			* UASElementStatusLibrary::GetMassDamageTakenMultiplier(EntityManager, Candidate.Entity, CurrentTime);
		const float HealthBeforeDamage = Health->CurrentHealth;
		ASMassMonsterRevive::ApplyDamage(EntityManager, Candidate.Entity, *Health, FinalDamage, CurrentTime);
		const FASMassMonsterReviveFragment* Revive =
			EntityManager.GetFragmentDataPtr<FASMassMonsterReviveFragment>(Candidate.Entity);
		const bool bIncapacitated = Revive && Revive->IsIncapacitated();
		Health->LastDamageInstigator = bHasInstigatorSnapshot ? InstigatorSnapshot.Handle : FASTargetHandle();
		if (Health->CurrentHealth > 0.0f && !bIncapacitated)
		{
			ApplyImpactReactionToMonster(EntityManager, Candidate.Entity, *Config,
				UASElementStatusLibrary::ResolveElementImpact(ImpactContext, Config->StaggerResistance, false), CurrentTime);
			UASElementStatusLibrary::ApplyHitStatusToMass(EntityManager, Candidate.Entity, ImpactContext,
				Config->StaggerResistance, CurrentTime);
		}
		if (bHasInstigatorSnapshot)
		{
			Health->PlayerDamageRevealEndTimeSeconds = FMath::Max(
				Health->PlayerDamageRevealEndTimeSeconds, CurrentTime + RevealSeconds);
			if (FASMassMonsterThreatFragment* Threats =
				EntityManager.GetFragmentDataPtr<FASMassMonsterThreatFragment>(Candidate.Entity))
			{
				Threats->AddThreat(InstigatorSnapshot.Handle, Config->DirectHitAggro,
					GetWorld()->GetTimeSeconds(), Config->AggroDecayPerSecond);
#if !UE_BUILD_SHIPPING
				UE_LOG(LogApocalypseSurvival, Log,
					TEXT("[MassMonsterTarget] DamageThreat Entity=%d TargetId=%llu Instigator=%d:%d Actor=%s Threat=%.2f"),
					Candidate.Entity.Index, static_cast<unsigned long long>(Candidate.Entity.AsNumber()),
					InstigatorSnapshot.Handle.Id, InstigatorSnapshot.Handle.Generation,
					*GetNameSafe(InstigatorSnapshot.Actor.Get()), Config->DirectHitAggro);
#endif
			}
			if (FASMassMonsterTargetFragment* Target =
				EntityManager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Candidate.Entity))
			{
				Target->RefreshTimeRemaining = 0.0f;
			}
		}

		// 쓰러짐으로 체력이 1에 머물러도 치명타의 피드백은 필요하다.
		if (Health->CurrentHealth < HealthBeforeDamage || (bIncapacitated && FinalDamage >= HealthBeforeDamage))
		{
			PlayNonlethalDamageAudio(GetWorld(), *Health, *Config, Candidate.Location);
			ReportMassDamageNumber(GetWorld(), DamageInstigator, EntityManager, Candidate.Entity, Candidate.Location,
				Config->HitRadius, FinalDamage, CurrentTime < Health->PlayerDamageRevealEndTimeSeconds,
				ImpactContext.bEnvironmentalDamageNumber);
			ASCombatEvents::ReportAmmoImpact(ImpactContext, GetWorld(), Candidate.Entity, Candidate.Location, Config->HitRadius * 2.0f);
		}
		InOutHitEntityIndices.Add(Candidate.Entity.Index);
		++DamagedCount;
	}
	QueueModuleHitEvents(GetWorld(), DamageInstigator, DamagedCount, Damage);
	if (RelicBoostedHits > 0)
	{
		InstigatorRelics->RelicLog(FString::Printf(TEXT("[피해-Mass 거리] 적중 %d마리 중 %d마리 거리 보정 x%.2f~x%.2f (기본 %.1f)"),
			DamagedCount, RelicBoostedHits, RelicMinMultiplier, RelicMaxMultiplier, Damage), FColor::Yellow);
	}
	return DamagedCount;
}

int32 UASMassMonsterSubsystem::ApplyDamageToMatchingMonsters(
	const float Damage,
	AActor* DamageInstigator,
	const int32 MaxTargets,
	const FASCombatImpactContext& ImpactContext,
	TFunctionRef<bool(FMassEntityHandle, const FVector&, const FASMassMonsterConfigFragment&)> Predicate)
{
	const AASGameState* State = GetWorld() ? GetWorld()->GetGameState<AASGameState>() : nullptr;
	if (State && State->IsGameEnded()) return 0;
	FString MutationError;
	if (!CanMutateEntities(MutationError) || bMutationInProgress || Damage <= 0.0f)
	{
		return 0;
	}

	TGuardValue<bool> MutationGuard(bMutationInProgress, true);
	CompactManagedEntities();
	FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	const double CurrentTime = GetWorld()->GetTimeSeconds();
	FASTargetSnapshot InstigatorSnapshot;
	const bool bHasInstigatorSnapshot = FindDamageInstigatorSnapshot(GetWorld(), DamageInstigator, InstigatorSnapshot);
	const float RevealSeconds = GetPlayerDamageRevealSeconds(GetWorld());
	// 8·9번 유물(거리 배율)은 대상마다 거리가 달라 여기서 개별 적용한다.
	const UASRelicComponent* InstigatorRelics = UASRelicComponent::FindRelicComponent(DamageInstigator);
	const int32 RelicDebugLevel = InstigatorRelics ? UASRelicComponent::GetDebugLevel() : 0;
	int32 RelicBoostedHits = 0;
	float RelicMinMultiplier = 0.0f;
	float RelicMaxMultiplier = 0.0f;
	auto TrackRelicDistance = [&](const float Multiplier, const FVector& Location, const FString& Breakdown)
	{
		if (RelicDebugLevel <= 0 || FMath::IsNearlyEqual(Multiplier, 1.0f))
		{
			return;
		}
		RelicMinMultiplier = RelicBoostedHits == 0 ? Multiplier : FMath::Min(RelicMinMultiplier, Multiplier);
		RelicMaxMultiplier = RelicBoostedHits == 0 ? Multiplier : FMath::Max(RelicMaxMultiplier, Multiplier);
		++RelicBoostedHits;
		if (RelicDebugLevel >= 2)
		{
			InstigatorRelics->RelicLog(FString::Printf(TEXT("[피해-Mass 거리] %s: %.1f -> %.1f [%s]"),
				*Location.ToCompactString(), Damage, Damage * Multiplier, *Breakdown), FColor::Yellow);
		}
	};

	int32 DamagedCount = 0;
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		FASMassMonsterHealthFragment* Health = EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
		const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
		const FASMassMonsterConfigFragment* Config =
			EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config
			|| !Predicate(Entity, Transform->GetTransform().GetLocation(), *Config))
		{
			continue;
		}

		// 유물 8·9번: 거리 배율
		FString RelicBreakdown;
		const FVector RelicTargetLocation = Transform->GetTransform().GetLocation();
		const float RelicDistanceMultiplier = InstigatorRelics
			? InstigatorRelics->GetDistanceDamageMultiplier(RelicTargetLocation, RelicDebugLevel > 0 ? &RelicBreakdown : nullptr) : 1.0f;
		TrackRelicDistance(RelicDistanceMultiplier, RelicTargetLocation, RelicBreakdown);

		// 속성: 약점 배율 × 표식 배율
		const UASCombatImpactSettings* ElementSettings = GetDefault<UASCombatImpactSettings>();
		const float WeaknessMultiplier = ElementSettings
			? ElementSettings->GetElementDamageMultiplier(ImpactContext.Element, Config->Element)
			: 1.0f;
		const float FinalDamage = Damage * RelicDistanceMultiplier * WeaknessMultiplier
			* UASElementStatusLibrary::GetMassDamageTakenMultiplier(EntityManager, Entity, CurrentTime);
		const float HealthBeforeDamage = Health->CurrentHealth;
		ASMassMonsterRevive::ApplyDamage(EntityManager, Entity, *Health, FinalDamage, CurrentTime);
		const FASMassMonsterReviveFragment* Revive = EntityManager.GetFragmentDataPtr<FASMassMonsterReviveFragment>(Entity);
		const bool bIncapacitated = Revive && Revive->IsIncapacitated();
		Health->LastDamageInstigator = bHasInstigatorSnapshot ? InstigatorSnapshot.Handle : FASTargetHandle();
		if (Health->CurrentHealth > 0.0f && !bIncapacitated)
		{
			ApplyImpactReactionToMonster(EntityManager, Entity, *Config,
				UASElementStatusLibrary::ResolveElementImpact(ImpactContext, Config->StaggerResistance, false), CurrentTime);
			UASElementStatusLibrary::ApplyHitStatusToMass(EntityManager, Entity, ImpactContext,
				Config->StaggerResistance, CurrentTime);
		}
		if (bHasInstigatorSnapshot)
		{
			Health->PlayerDamageRevealEndTimeSeconds = FMath::Max(
				Health->PlayerDamageRevealEndTimeSeconds, CurrentTime + RevealSeconds);
			if (FASMassMonsterThreatFragment* Threats =
				EntityManager.GetFragmentDataPtr<FASMassMonsterThreatFragment>(Entity))
			{
				Threats->AddThreat(InstigatorSnapshot.Handle, Config->DirectHitAggro,
					GetWorld()->GetTimeSeconds(), Config->AggroDecayPerSecond);
#if !UE_BUILD_SHIPPING
				const FMassNetworkIDFragment* NetworkId =
					EntityManager.GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
				const uint32 MassNetworkId = NetworkId && NetworkId->NetID.IsValid()
					? NetworkId->NetID.GetValue()
					: 0;
				UE_LOG(LogApocalypseSurvival, Log,
					TEXT("[MassMonsterTarget] DamageThreat Entity=%d TargetId=%llu Instigator=%d:%d Actor=%s Threat=%.2f MassNetworkId=%u"),
					Entity.Index, static_cast<unsigned long long>(Entity.AsNumber()),
					InstigatorSnapshot.Handle.Id, InstigatorSnapshot.Handle.Generation,
					*GetNameSafe(InstigatorSnapshot.Actor.Get()), Config->DirectHitAggro, MassNetworkId);
#endif
			}
			if (FASMassMonsterTargetFragment* Target =
				EntityManager.GetFragmentDataPtr<FASMassMonsterTargetFragment>(Entity))
			{
				Target->RefreshTimeRemaining = 0.0f;
			}
		}

		// 쓰러짐으로 체력이 1에 머물러도 치명타의 피드백은 필요하다.
		if (Health->CurrentHealth < HealthBeforeDamage || (bIncapacitated && FinalDamage >= HealthBeforeDamage))
		{
			PlayNonlethalDamageAudio(GetWorld(), *Health, *Config, RelicTargetLocation);
			ReportMassDamageNumber(GetWorld(), DamageInstigator, EntityManager, Entity, RelicTargetLocation,
				Config->HitRadius, FinalDamage, CurrentTime < Health->PlayerDamageRevealEndTimeSeconds,
				ImpactContext.bEnvironmentalDamageNumber);
			ASCombatEvents::ReportAmmoImpact(ImpactContext, GetWorld(), Entity, RelicTargetLocation, Config->HitRadius * 2.0f);
		}
		++DamagedCount;
		if (MaxTargets > 0 && DamagedCount >= MaxTargets)
		{
			break;
		}
	}
	QueueModuleHitEvents(GetWorld(), DamageInstigator, DamagedCount, Damage);
	if (RelicBoostedHits > 0)
	{
		InstigatorRelics->RelicLog(FString::Printf(TEXT("[피해-Mass 거리] 적중 %d마리 중 %d마리 거리 보정 x%.2f~x%.2f (기본 %.1f)"),
			DamagedCount, RelicBoostedHits, RelicMinMultiplier, RelicMaxMultiplier, Damage), FColor::Yellow);
	}
	return DamagedCount;
}

FASMassMonsterStateCounts UASMassMonsterSubsystem::GetManagedMonsterStateCounts() const
{
	FASMassMonsterStateCounts Counts;
	if (!SpawnerSubsystem)
	{
		return Counts;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	for (const FMassEntityHandle Entity : ManagedEntities)
	{
		if (!EntityManager.IsEntityValid(Entity))
		{
			continue;
		}

		const FASMassMonsterBehaviorFragment* Behavior =
			EntityManager.GetFragmentDataPtr<FASMassMonsterBehaviorFragment>(Entity);
		if (!Behavior)
		{
			continue;
		}

		++Counts.Total;
		switch (Behavior->State)
		{
		case EASMassMonsterState::Idle: ++Counts.Idle; break;
		case EASMassMonsterState::Chase: ++Counts.Chase; break;
		case EASMassMonsterState::Attack: ++Counts.Attack; break;
		case EASMassMonsterState::ReturnHome: ++Counts.ReturnHome; break;
		case EASMassMonsterState::Dead: ++Counts.Dead; break;
		default: break;
		}
	}

	return Counts;
}

bool UASMassMonsterSubsystem::CanMutateEntities(FString& OutError) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		OutError = TEXT("No world is available.");
		return false;
	}
	if (World->GetNetMode() == NM_Client)
	{
		OutError = TEXT("Mass monster mutations are server-only.");
		return false;
	}
	if (!SpawnerSubsystem)
	{
		OutError = TEXT("UMassSpawnerSubsystem is unavailable.");
		return false;
	}
	if (SpawnerSubsystem->GetEntityManagerChecked().IsProcessing())
	{
		ASCombatDiagnostics::Record(this, TEXT("Mass.MutationRejected EntityManagerIsProcessing"));
		OutError = TEXT("Mass Entity processing is active; defer this mutation until processing completes.");
		return false;
	}
	return true;
}

void UASMassMonsterSubsystem::CompactManagedEntities()
{
	if (!SpawnerSubsystem)
	{
		ManagedEntities.Reset();
		return;
	}

	const FMassEntityManager& EntityManager = SpawnerSubsystem->GetEntityManagerChecked();
	ManagedEntities.RemoveAllSwap([&EntityManager](const FMassEntityHandle Entity)
	{
		return !EntityManager.IsEntityValid(Entity);
	}, EAllowShrinking::No);
}
