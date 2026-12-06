#include "Quests/World/ASQuestMonsterSpawner.h"

#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Components/SceneComponent.h"
#include "Components/ArrowComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Loading/ASMonsterAssetPreloadSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Quests/ASQuestComponent.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "TimerManager.h"
#include "Misc/ScopeExit.h"
#include "Quests/World/ASQuestTargetRegistry.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

AASQuestMonsterSpawner::AASQuestMonsterSpawner()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	UArrowComponent* Arrow = CreateDefaultSubobject<UArrowComponent>(TEXT("SpawnDirection"));
	Arrow->SetupAttachment(RootComponent);
	Arrow->ArrowColor = FColor(160, 80, 255);
}

void AASQuestMonsterSpawner::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority()) return;
	// Polling also handles delayed profile restoration, host controller replacement and streamed levels.
	GetWorldTimerManager().SetTimer(RefreshTimer, this, &ThisClass::RefreshSpawnState, 0.5f, true);
	RefreshSpawnState();
}

void AASQuestMonsterSpawner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetWorld()) GetWorldTimerManager().ClearTimer(RefreshTimer);
	if (HasAuthority()) ClearSpawnedMonsters();
	Super::EndPlay(EndPlayReason);
}

UASQuestComponent* AASQuestMonsterSpawner::FindHostQuests() const
{
	if (!HasAuthority() || !GetWorld() || GetNetMode() == NM_DedicatedServer) return nullptr;
	// Same host policy as ASLobbyGameMode: the server's local controller owns the room.
	// Never fall back to PlayerArray[0], which can be a remote player after travel.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (Controller && Controller->IsLocalController() && Controller->PlayerState)
			return Controller->PlayerState->FindComponentByClass<UASQuestComponent>();
	}
	return nullptr;
}

int32 AASQuestMonsterSpawner::GetRemainingObjectiveCount(const FASQuestProgress& Progress, const FName Id)
{
	if (Id.IsNone() || Progress.Status != EASQuestStatus::InProgress || !Progress.HasValidObjectives()) return 0;
	for (const int32 Index : Progress.GetEligibleObjectiveIndices())
	{
		const FASQuestObjectiveDefinition& Objective = Progress.Definition->Objectives[Index];
		if (Objective.ObjectiveId == Id && Objective.ObjectiveType == EASQuestObjectiveType::EnemyKilled)
			return FMath::Max(0, Objective.RequiredCount - Progress.Objectives[Index].CurrentCount);
	}
	return 0;
}

int32 AASQuestMonsterSpawner::GetAliveMonsterCount() const
{
	int32 Count = 0;
	for (const auto& Monster : SpawnedMonsters)
		if (Monster.IsValid() && !Monster->IsActorBeingDestroyed() && !Monster->IsDead()) ++Count;
	return Count;
}

void AASQuestMonsterSpawner::ClearSpawnedMonsters()
{
	// Dead monsters retain their normal corpse/drop lifecycle. Only this spawner's live actors are removed.
	TArray<TWeakObjectPtr<AASMonsterCharacter>> Previous = MoveTemp(SpawnedMonsters);
	SpawnedMonsters.Reset();
	for (const auto& Monster : Previous)
		if (Monster.IsValid() && !Monster->IsActorBeingDestroyed() && !Monster->IsDead()) Monster->Destroy();
	NextSpawnTime = 0.0;
}

void AASQuestMonsterSpawner::RefreshSpawnState()
{
	if (!HasAuthority() || !GetWorld() || IsActorBeingDestroyed()) return;
	if (const UASMonsterAssetPreloadSubsystem* Preload = GetWorld()->GetSubsystem<UASMonsterAssetPreloadSubsystem>();
		Preload && Preload->IsPreparingInitialAssets())
	{
		return;
	}
	ON_SCOPE_EXIT
	{
		const int32 Alive = GetAliveMonsterCount();
		if (Alive != LastPublishedAliveCount)
		{
			LastPublishedAliveCount = Alive;
			if (auto* Targets = GetWorld()->GetSubsystem<UASQuestTargetRegistry>()) Targets->NotifyTargetsChanged();
		}
	};
	const AASGameState* State = GetWorld()->GetGameState<AASGameState>();
	UASQuestComponent* Host = FindHostQuests();
	if (Host != CurrentHost.Get())
	{
		ClearSpawnedMonsters();
		CurrentHost = Host;
	}
	FASQuestProgress Progress;
	const UASQuestDefinition* Definition = QuestDefinition.Get();
	const int32 Remaining = !(State && State->IsGameEnded()) && Host && Host->IsPersistenceReady() && Definition
		&& Host->GetQuestProgress(Definition->QuestId, Progress) && Progress.Definition == Definition
		? GetRemainingObjectiveCount(Progress, ObjectiveId) : 0;
	if (Remaining <= 0)
	{
		ClearSpawnedMonsters();
		return;
	}

	UClass* Class = MonsterClass.Get();
	if (!Class || Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)) return;
	const FASQuestObjectiveDefinition* Objective = Definition->Objectives.FindByPredicate(
		[this](const FASQuestObjectiveDefinition& Value) { return Value.ObjectiveId == ObjectiveId; });
	const AASMonsterCharacter* Defaults = Class->GetDefaultObject<AASMonsterCharacter>();
	// A wrong monster preset must not produce an endless, uncompletable encounter.
	if (!Defaults || !Objective || (Objective->GetTargetMonsterDefinition()
		&& Defaults->GetMonsterDefinition() != Objective->GetTargetMonsterDefinition())) return;

	const double Now = GetWorld()->GetTimeSeconds();
	bool bLostMonster = false;
	for (auto& Monster : SpawnedMonsters)
	{
		if (Monster.IsStale() || (Monster.IsValid() && (Monster->IsActorBeingDestroyed() || Monster->IsDead())))
		{
			Monster.Reset();
			bLostMonster = true;
		}
	}
	if (bLostMonster) NextSpawnTime = Now + FMath::Max(0.5f, RespawnDelay);
	const int32 Desired = FMath::Min(FMath::Clamp(SpawnCount, 1, 64), Remaining);
	// Another encounter can also grant kill credit for the same monster definition.
	int32 Alive = GetAliveMonsterCount();
	for (int32 Index = SpawnedMonsters.Num() - 1; Index >= 0 && Alive > Desired; --Index)
	{
		auto& Monster = SpawnedMonsters[Index];
		if (Monster.IsValid()) { Monster->Destroy(); Monster.Reset(); --Alive; }
	}
	if (Now < NextSpawnTime || Alive >= Desired) return;
	SpawnedMonsters.SetNum(FMath::Max(SpawnedMonsters.Num(), FMath::Clamp(SpawnCount, 1, 64)));
	for (int32 Index = 0; Index < SpawnedMonsters.Num() && Alive < Desired; ++Index)
	{
		if (SpawnedMonsters[Index].IsValid()) continue;
		FTransform Local = SpawnPoints.IsValidIndex(Index) ? SpawnPoints[Index]
			: FTransform(FVector(Index * FMath::Max(50.0f, SpawnSpacing), 0.0f, 0.0f));
		const FTransform Transform = Local * GetActorTransform();
		if (AASMonsterCharacter* Monster = GetWorld()->SpawnActorDeferred<AASMonsterCharacter>(Class, Transform, this,
			nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding))
		{
			Monster->SetCountsTowardNightWave(false);
			Monster->FinishSpawning(Transform);
			if (IsValid(Monster) && !Monster->IsActorBeingDestroyed())
			{
				SpawnedMonsters[Index] = Monster;
				++Alive;
			}
		}
	}
	NextSpawnTime = Now + FMath::Max(0.5f, RespawnDelay);
}

#if WITH_EDITOR
EDataValidationResult AASQuestMonsterSpawner::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	const UASQuestDefinition* Definition = QuestDefinition.LoadSynchronous();
	const UClass* Class = MonsterClass.LoadSynchronous();
	const FASQuestObjectiveDefinition* Objective = Definition ? Definition->Objectives.FindByPredicate(
		[this](const FASQuestObjectiveDefinition& Value) { return Value.ObjectiveId == ObjectiveId; }) : nullptr;
	const AASMonsterCharacter* Defaults = Class ? Class->GetDefaultObject<AASMonsterCharacter>() : nullptr;
	if (!Objective || Objective->ObjectiveType != EASQuestObjectiveType::EnemyKilled || !Defaults
		|| Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
		|| SpawnCount < 1 || SpawnCount > 64 || RespawnDelay < 0.5f || SpawnSpacing < 50.0f
		|| (Objective->GetTargetMonsterDefinition() && Objective->GetTargetMonsterDefinition() != Defaults->GetMonsterDefinition()))
	{
		Context.AddError(NSLOCTEXT("QuestSpawner", "InvalidSetup", "Select a quest, its Defeat Monster objective, a matching concrete monster class, and valid spawn counts/timing."));
		return EDataValidationResult::Invalid;
	}
	return Parent == EDataValidationResult::Invalid ? Parent : EDataValidationResult::Valid;
}
#endif
