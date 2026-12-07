#include "Mass/Monster/Processors/ASMassMonsterDeathProcessor.h"

#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterDeathExplosionFragments.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Core/Framework/ASGameMode.h"
#include "Core/Rewards/ASRunRewardComponent.h"
#include "Core/Framework/ASGameState.h"
#include "Core/Rewards/ASExperienceShare.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "Items/Loot/ASMonsterDropSubsystem.h"
#include "Quests/ASQuestEventLibrary.h"
#include "Core/Combat/ASCombatEvents.h"
#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "MassCommonFragments.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterDeathProcessor)

namespace
{
	struct FASPendingMonsterDrop
	{
		FDataTableRowHandle DropGroup;
		FVector Location = FVector::ZeroVector;
		TWeakObjectPtr<AController> KillerController;
	};
	struct FASPendingQuestKill
	{
		TWeakObjectPtr<UASMonsterDefinition> Definition;
		TWeakObjectPtr<AController> Killer;
	};
	struct FASPendingExperience
	{
		int32 BaseExperience = 0;
		FVector DeathLocation = FVector::ZeroVector;
		TWeakObjectPtr<AController> Killer;
	};
}

UASMassMonsterDeathProcessor::UASMassMonsterDeathProcessor()
	: NewlyDeadQuery(*this)
	, DeadQuery(*this)
	, PendingDestroyQuery(*this)
{
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Behavior;
	ExecutionOrder.ExecuteBefore.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	// 사망 집계와 경험치 지급은 GameMode, PlayerState, TimerManager를 만지므로 게임 스레드에서 실행한다.
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterDeathProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	NewlyDeadQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadWrite);
	NewlyDeadQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	NewlyDeadQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadWrite);
	NewlyDeadQuery.AddRequirement<FASMassMonsterTargetFragment>(EMassFragmentAccess::ReadWrite);
	NewlyDeadQuery.AddRequirement<FASMassMonsterReviveFragment>(EMassFragmentAccess::ReadWrite,
		EMassFragmentPresence::Optional);
	NewlyDeadQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	NewlyDeadQuery.AddConstSharedRequirement<FASMassMonsterReviveConfigFragment>(EMassFragmentPresence::Optional);
	NewlyDeadQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::None);

	DeadQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadWrite);
	DeadQuery.AddRequirement<FASMassMonsterDeathExplosionRuntimeFragment>(EMassFragmentAccess::None, EMassFragmentPresence::None);
	DeadQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::All);
	DeadQuery.AddTagRequirement<FASMassMonsterPendingDestroyTag>(EMassFragmentPresence::None);

	PendingDestroyQuery.AddTagRequirement<FASMassMonsterPendingDestroyTag>(EMassFragmentPresence::All);
}

void UASMassMonsterDeathProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterDeathProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterDeathProcessor);

	int32 NewlyDeadCount = 0;
	TArray<FASPendingExperience> PendingExperience;
	TArray<FASPendingMonsterDrop> PendingDrops;
	TArray<FASPendingQuestKill> PendingQuestKills;
	const UASMonsterTargetSubsystem* MonsterTargets = GetWorld()
		? GetWorld()->GetSubsystem<UASMonsterTargetSubsystem>()
		: nullptr;
	NewlyDeadQuery.ForEachEntityChunk(Context, [&NewlyDeadCount, &PendingExperience, &PendingDrops, &PendingQuestKills, MonsterTargets, ScoreWorld = GetWorld()](FMassExecutionContext& Context)
	{
		const TArrayView<FASMassMonsterHealthFragment> Healths = Context.GetMutableFragmentView<FASMassMonsterHealthFragment>();
		const TConstArrayView<FTransformFragment> Transforms = Context.GetFragmentView<FTransformFragment>();
		const TArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetMutableFragmentView<FASMassMonsterBehaviorFragment>();
		const TArrayView<FASMassMonsterTargetFragment> Targets = Context.GetMutableFragmentView<FASMassMonsterTargetFragment>();
		const TArrayView<FASMassMonsterReviveFragment> Revives = Context.GetMutableFragmentView<FASMassMonsterReviveFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const FASMassMonsterReviveConfigFragment* ReviveConfig = Context.GetConstSharedFragmentPtr<FASMassMonsterReviveConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterHealthFragment& Health = Healths[EntityIt];
			if (Health.CurrentHealth > 0.0f || Health.bDeathTimerStarted)
			{
				continue;
			}

			Health.CurrentHealth = 0.0f;
			Health.DeathTimeRemaining = ReviveConfig && ReviveConfig->bCanSelfRevive
				? ReviveConfig->CorpseDuration : Config.DeathDespawnDelay;
			Health.bDeathTimerStarted = true;
			if (!Revives.IsEmpty())
			{
				Revives[EntityIt].State = EASMassMonsterReviveState::Dead;
			}
			if (const UASMassMonsterAudioProfile* Profile = Config.AudioProfile.Get())
			{
				Profile->PlayEventAtLocation(ScoreWorld, Profile->GetDeathEvent(Health.ReviveAudio.bFinishedWhileDowned),
					Transforms[EntityIt].GetTransform().GetLocation());
			}
			if (!Health.bFinalBossPurgePending)
			{
				FASPendingQuestKill& QuestKill = PendingQuestKills.AddDefaulted_GetRef();
				QuestKill.Definition = Config.SourceMonsterDefinition.Get();
				// Score changes no entities or delegates inside the Mass query.
				UASRunRewardComponent::ReportMonsterDefeated(ScoreWorld, Config.SourceMonsterDefinition.Get());
				if (MonsterTargets)
				{
					FASTargetSnapshot KillerSnapshot;
					if (MonsterTargets->ResolveTarget(Health.LastDamageInstigator, KillerSnapshot))
					{
						APawn* KillerPawn = Cast<APawn>(KillerSnapshot.Actor.Get());
						if (AController* KillerController = KillerPawn ? KillerPawn->GetController() : nullptr)
						{
							QuestKill.Killer = KillerController;
							const bool bAwardDropsAndExperience = Revives.IsEmpty() || !Revives[EntityIt].bRaisedByOther;
							if (bAwardDropsAndExperience && Config.ExperienceReward > 0)
							{
								FASPendingExperience& Experience = PendingExperience.AddDefaulted_GetRef();
								Experience.BaseExperience = Config.ExperienceReward;
								Experience.DeathLocation = Transforms[EntityIt].GetTransform().GetLocation();
								Experience.Killer = KillerController;
							}
							if (bAwardDropsAndExperience && Config.DropGroup.DataTable && !Config.DropGroup.RowName.IsNone())
							{
								FASPendingMonsterDrop& PendingDrop = PendingDrops.AddDefaulted_GetRef();
								PendingDrop.DropGroup = Config.DropGroup;
								PendingDrop.Location = Transforms[EntityIt].GetTransform().GetLocation();
								PendingDrop.KillerController = KillerController;
							}
						}
					}
				}
				++NewlyDeadCount;
			}
			Behaviors[EntityIt].State = EASMassMonsterState::Dead;
			Targets[EntityIt].Reset();
			Context.Defer().AddTag<FASMassMonsterDeadTag>(Context.GetEntity(EntityIt));
		}
	});

	// Broadcast outside Mass processing: quest callbacks may change gameplay or entity state.
	if (NewlyDeadCount > 0)
	{
		if (UWorld* World = GetWorld())
		{
			const AASGameState* GameState = World->GetGameState<AASGameState>();
			const bool bDiedAtNight = GameState && GameState->GetCurrentPhase() == EGamePhase::Night;
			const TWeakObjectPtr<AASGameMode> WeakMode = World->GetAuthGameMode<AASGameMode>();
			// One callback guarantees quest receipts exist before kill accounting can end the run.
			World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(
				World, [World, WeakMode, NewlyDeadCount, bDiedAtNight, PendingExperience = MoveTemp(PendingExperience),
					PendingDrops = MoveTemp(PendingDrops), PendingQuestKills = MoveTemp(PendingQuestKills)]()
				{
					for (const FASPendingQuestKill& Kill : PendingQuestKills)
					{
						FASQuestEventLibrary::ReportMonsterDefeated(World, Kill.Definition.Get(), Kill.Killer.Get());
						ASCombatEvents::ReportEnemyKilled(Kill.Killer.Get());
					}
					for (const FASPendingExperience& Experience : PendingExperience)
					{
						FASExperienceShare::AwardExperienceNear(World, Experience.BaseExperience,
							Experience.DeathLocation, Experience.Killer.Get());
					}
					if (AASGameMode* GameMode = WeakMode.Get())
					{
						GameMode->OnEnemiesKilled(NewlyDeadCount, nullptr, bDiedAtNight);
						if (UASMonsterDropSubsystem* DropSubsystem = GameMode->GetWorld()->GetSubsystem<UASMonsterDropSubsystem>())
						{
							for (const FASPendingMonsterDrop& PendingDrop : PendingDrops)
							{
								DropSubsystem->SpawnDrops(PendingDrop.DropGroup, PendingDrop.Location,
									PendingDrop.KillerController.Get());
							}
						}
					}
				}));
		}
	}

	const float DeltaTime = Context.GetDeltaTimeSeconds();
	DeadQuery.ForEachEntityChunk(Context, [DeltaTime](FMassExecutionContext& Context)
	{
		const TArrayView<FASMassMonsterHealthFragment> Healths = Context.GetMutableFragmentView<FASMassMonsterHealthFragment>();
		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FASMassMonsterHealthFragment& Health = Healths[EntityIt];
			if (!Health.bDeathTimerStarted)
			{
				continue;
			}

			Health.DeathTimeRemaining = FMath::Max(0.0f, Health.DeathTimeRemaining - DeltaTime);
			if (Health.DeathTimeRemaining <= 0.0f)
			{
				Context.Defer().AddTag<FASMassMonsterPendingDestroyTag>(Context.GetEntity(EntityIt));
			}
		}
	});

	PendingDestroyQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
	{
		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			Context.Defer().DestroyEntity(Context.GetEntity(EntityIt));
		}
	});
}
