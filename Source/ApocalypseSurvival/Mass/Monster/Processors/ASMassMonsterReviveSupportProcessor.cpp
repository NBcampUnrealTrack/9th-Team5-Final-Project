#include "Mass/Monster/Processors/ASMassMonsterReviveSupportProcessor.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Core/Framework/ASGameMode.h"
#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "Mass/Monster/Audio/ASMonsterAudioDirector.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveSupportTypes.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterReviveTypes.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Processors/ASMassMonsterBehaviorProcessor.h"
#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterReviveSupportProcessor)

namespace
{
	struct FCorpse
	{
		FMassEntityHandle Entity;
		FVector Location;
	};

	struct FRequestedRaise
	{
		FMassEntityHandle Entity;
		FMassEntityHandle Caster;
		FVector Origin;
		float Range = 0.0f;
	};

	bool CanRaise(const FASMassMonsterHealthFragment& Health, const FASMassMonsterReviveFragment& Revive,
		const FASMassMonsterReviveConfigFragment& Config)
	{
		return Config.CanBeRaisedByOther() && !Revive.bRaisedByOther && Revive.State == EASMassMonsterReviveState::Dead
			&& Health.CurrentHealth <= 0.0f && Health.bDeathTimerStarted && Health.DeathTimeRemaining > 0.0f;
	}

	void StopCast(FASMassMonsterReviveSupportFragment& Support, FASMassMonsterVisualStateFragment& Visual,
		FASMassMonsterCombatFragment& Combat, const double Now)
	{
		for (const TWeakObjectPtr<AASMonsterAttackIndicatorActor>& Indicator : Support.Indicators)
		{
			if (AASMonsterAttackIndicatorActor* Actor = Indicator.Get())
			{
				Actor->Destroy();
			}
		}
		Support.Targets.Reset();
		Support.Indicators.Reset();
		Visual = {};
		Combat.AttackState = EASMassMonsterAttackState::Ready;
		Combat.AttackStartTimeSeconds = 0.0;
		Combat.PhaseEndTimeSeconds = Now;
	}

	bool TryRaise(FMassEntityManager& Manager, FMassExecutionContext& Context, const FRequestedRaise& Request,
		const double Now)
	{
		const FMassEntityHandle Entity = Request.Entity;
		if (!Manager.IsEntityValid(Entity) || !Manager.DoesEntityHaveElement<FASMassMonsterDeadTag>(Entity)
			|| Manager.DoesEntityHaveElement<FASMassMonsterPendingDestroyTag>(Entity))
		{
			return false;
		}
		auto& Revive = Manager.GetFragmentDataChecked<FASMassMonsterReviveFragment>(Entity);
		auto& Health = Manager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Entity);
		const auto& Config = Manager.GetConstSharedFragmentDataChecked<FASMassMonsterReviveConfigFragment>(Entity);
		const FTransform& Transform = Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetTransform();
		const FVector Location = Transform.GetLocation();
		if (!CanRaise(Health, Revive, Config) || FVector::DistSquared(Request.Origin, Location) > FMath::Square(Request.Range))
		{
			return false;
		}

		auto& Combat = Manager.GetFragmentDataChecked<FASMassMonsterCombatFragment>(Entity);
		if (Revive.bRevivedOnce)
		{
			auto& Stats = Manager.GetFragmentDataChecked<FASMassMonsterRuntimeStatsFragment>(Entity);
			Stats.MoveSpeed = Revive.MoveSpeedBeforeEnrage;
			Stats.AttackPower = Revive.AttackPowerBeforeEnrage;
			Combat.AttackCooldownMultiplier = 1.0f;
		}
		Combat.AttackState = EASMassMonsterAttackState::Ready;
		Combat.AttackStartTimeSeconds = 0.0;
		Combat.PhaseEndTimeSeconds = Now;
		if (auto* Timing = Manager.GetFragmentDataPtr<FASMassMonsterAttackTimingFragment>(Entity))
		{
			Timing->ClearRequest();
		}
		const auto* Monster = Manager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
		const auto* Traversal = Manager.GetConstSharedFragmentDataPtr<FASMassMonsterProneTraversalConfigFragment>(Entity);
		const float CorpseDuration = Config.bCanSelfRevive ? Config.CorpseDuration
			: (Monster ? Monster->DeathDespawnDelay : Health.DeathTimeRemaining);
		const float DeathAge = FMath::Max(0.0f, CorpseDuration - Health.DeathTimeRemaining);
		const double DownedStartTimeSeconds = Now - DeathAge;
		bool bCanStand = !Traversal || DeathAge >= Traversal->FallDuration;
		UWorld* World = Manager.GetWorld();
		auto* Bodies = World ? World->GetSubsystem<UASMassMonsterTargetQuerySubsystem>() : nullptr;
		const auto* Radius = Manager.GetFragmentDataPtr<FAgentRadiusFragment>(Entity);
		const auto* Height = Manager.GetFragmentDataPtr<FAgentHeightFragment>(Entity);
		if (bCanStand && Bodies && Radius && Height)
		{
			bCanStand = Bodies->TryReserveStandingSpace(Entity,
				{Location, FMath::Max(1.0f, Radius->Radius), Height->Height}, Transform, Traversal, DownedStartTimeSeconds);
		}

		const float PlayRate = FMath::Max(UE_SMALL_NUMBER, Config.GetUpPlayRate);
		Revive.State = bCanStand ? EASMassMonsterReviveState::GettingUp : EASMassMonsterReviveState::Downed;
		Revive.bRaisedByOther = true;
		Revive.bRevivedOnce = true;
		Revive.StateEndTimeSeconds = bCanStand ? Now + Config.GetUpDuration / PlayRate : Now;
		Health.CurrentHealth = 1.0f;
		Health.bIncapacitated = true;
		Health.bDeathTimerStarted = false;
		Health.DeathTimeRemaining = 0.0f;
		Health.ReviveAudio.bFinishedWhileDowned = false;
		Health.LastDamageInstigator = {};
		Manager.GetFragmentDataChecked<FASMassMonsterBehaviorFragment>(Entity).State = EASMassMonsterState::Idle;
		auto& Visual = Manager.GetFragmentDataChecked<FASMassMonsterVisualStateFragment>(Entity);
		Visual.State = bCanStand ? EASMassMonsterVisualState::GettingUp : EASMassMonsterVisualState::Downed;
		Visual.StartTimeSeconds = bCanStand ? Now : DownedStartTimeSeconds;
		Visual.PlayRate = bCanStand ? PlayRate : 1.0f;
		if (const UASMassMonsterAudioProfile* Profile = Monster ? Monster->AudioProfile.Get() : nullptr;
			bCanStand && !Config.bCanSelfRevive && Profile && Profile->GetUpSound)
		{
			++Health.ReviveAudio.GetUpSequence;
			Profile->PlayEventAtLocation(Manager.GetWorld(), EASMassMonsterAudioEvent::GetUp, Location);
		}
		Context.Defer().RemoveTag<FASMassMonsterDeadTag>(Entity);
		return true;
	}
}

UASMassMonsterReviveSupportProcessor::UASMassMonsterReviveSupportProcessor()
	: Doctors(*this), Corpses(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterBehaviorProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterReviveSupportProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	Doctors.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	Doctors.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadWrite);
	Doctors.AddRequirement<FASMassMonsterReviveSupportFragment>(EMassFragmentAccess::ReadWrite);
	Doctors.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadWrite);
	Doctors.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	Doctors.AddRequirement<FASMassMonsterAttackTimingFragment>(EMassFragmentAccess::ReadWrite);
	Doctors.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	Doctors.AddConstSharedRequirement<FASMassMonsterReviveSupportConfigFragment>(EMassFragmentPresence::All);
	Doctors.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::Optional);

	Corpses.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	Corpses.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterReviveFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterRuntimeStatsFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterAttackTimingFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddRequirement<FASMassMonsterVisualStateFragment>(EMassFragmentAccess::ReadWrite);
	Corpses.AddConstSharedRequirement<FASMassMonsterReviveConfigFragment>(EMassFragmentPresence::All);
	Corpses.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::All);
	Corpses.AddTagRequirement<FASMassMonsterPendingDestroyTag>(EMassFragmentPresence::None);
}

void UASMassMonsterReviveSupportProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World || !Doctors.HasMatchingEntities())
	{
		return;
	}

	TArray<FCorpse> AvailableCorpses;
	Corpses.ForEachEntityChunk(Context, [&AvailableCorpses](FMassExecutionContext& Chunk)
	{
		const auto Healths = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Revives = Chunk.GetFragmentView<FASMassMonsterReviveFragment>();
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterReviveConfigFragment>();
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			if (CanRaise(Healths[It], Revives[It], Config))
			{
				AvailableCorpses.Add({Chunk.GetEntity(It), Transforms[It].GetTransform().GetLocation()});
			}
		}
	});

	const double Now = World->GetTimeSeconds();
	UASMonsterAudioDirector* Director = World->GetSubsystem<UASMonsterAudioDirector>();
	TArray<FRequestedRaise> RequestedRaises;
	Doctors.ForEachEntityChunk(Context, [World, Director, Now, &AvailableCorpses, &RequestedRaises](FMassExecutionContext& Chunk)
	{
		const auto Healths = Chunk.GetMutableFragmentView<FASMassMonsterHealthFragment>();
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto HitReactions = Chunk.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const auto Supports = Chunk.GetMutableFragmentView<FASMassMonsterReviveSupportFragment>();
		const auto Visuals = Chunk.GetMutableFragmentView<FASMassMonsterVisualStateFragment>();
		const auto Combats = Chunk.GetMutableFragmentView<FASMassMonsterCombatFragment>();
		const auto Timings = Chunk.GetMutableFragmentView<FASMassMonsterAttackTimingFragment>();
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterReviveSupportConfigFragment>();
		const auto* Monster = Chunk.GetConstSharedFragmentPtr<FASMassMonsterConfigFragment>();
		const UASMassMonsterAudioProfile* Profile = Monster ? Monster->AudioProfile.Get() : nullptr;
		for (FMassExecutionContext::FEntityIterator It = Chunk.CreateEntityIterator(); It; ++It)
		{
			auto& Support = Supports[It];
			auto& Visual = Visuals[It];
			auto& Combat = Combats[It];
			auto& Health = Healths[It];
			const bool bAlive = Health.CurrentHealth > 0.0f;
			const FMassEntityHandle Caster = Chunk.GetEntity(It);
			const FVector Origin = Transforms[It].GetTransform().GetLocation();
			if (!Support.Targets.IsEmpty())
			{
				if (bAlive && Now < Support.CastEndTimeSeconds)
				{
					continue;
				}
				if (bAlive)
				{
					for (const FMassEntityHandle Target : Support.Targets)
					{
						RequestedRaises.Add({Target, Caster, Origin, Config.CastRange});
					}
					Support.ReadyTimeSeconds = Now + Config.Cooldown;
				}
				if (Health.ReviveAudio.CastEndServerTimeSeconds > 0.0f)
				{
					Health.ReviveAudio.CastEndServerTimeSeconds = 0.0f;
					if (Director)
					{
						Director->StopMassCastLoop(Caster, !bAlive);
					}
				}
				StopCast(Support, Visual, Combat, Now);
				continue;
			}

			const bool bActionReady = Combat.AttackState == EASMassMonsterAttackState::Ready
				|| (Combat.AttackState == EASMassMonsterAttackState::Recovering && Now >= Combat.PhaseEndTimeSeconds);
			if (!bAlive || !bActionReady || HitReactions[It].IsControlActive(Now) || Now < Support.ReadyTimeSeconds
				|| Support.CastCount >= Config.MaxCasts || AvailableCorpses.IsEmpty())
			{
				continue;
			}

			TArray<const FCorpse*, TInlineAllocator<3>> InRange;
			const double SearchDistanceSquared = FMath::Square(FMath::Min(Config.SearchRadius, Config.CastRange));
			for (const FCorpse& Corpse : AvailableCorpses)
			{
				if (FVector::DistSquared(Origin, Corpse.Location) <= SearchDistanceSquared)
				{
					InRange.Add(&Corpse);
				}
			}
			if (InRange.IsEmpty())
			{
				continue;
			}
			InRange.Sort([Origin](const FCorpse& A, const FCorpse& B)
			{
				const double DistanceA = FVector::DistSquared(Origin, A.Location);
				const double DistanceB = FVector::DistSquared(Origin, B.Location);
				return DistanceA == DistanceB ? A.Entity.Index < B.Entity.Index : DistanceA < DistanceB;
			});
			for (int32 Index = 0; Index < FMath::Min(InRange.Num(), Config.MaxCorpsesPerCast); ++Index)
			{
				const FCorpse& Corpse = *InRange[Index];
				Support.Targets.Add(Corpse.Entity);
				if (Config.IndicatorClass)
				{
					const FTransform Pose(Corpse.Location);
					if (auto* Indicator = World->SpawnActorDeferred<AASMonsterAttackIndicatorActor>(Config.IndicatorClass,
						Pose, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
					{
						Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, Config.IndicatorRadius,
							0.0f, 0.0f, Config.WindupDuration);
						Indicator->FinishSpawning(Pose);
						Indicator->SetLifeSpan(Config.WindupDuration);
						Support.Indicators.Add(Indicator);
					}
				}
			}
			++Support.CastCount;
			Support.CastEndTimeSeconds = Now + Config.WindupDuration;
			Timings[It].ClearRequest();
			Combat.BeginAttack(EASMassMonsterAttackState::Windup, Now, Support.CastEndTimeSeconds);
			Visual.State = EASMassMonsterVisualState::Casting;
			Visual.StartTimeSeconds = Now;
			Visual.PlayRate = 1.0f;
			if (Profile && Profile->CastLoopSound)
			{
				Health.ReviveAudio.CastEndServerTimeSeconds = static_cast<float>(Support.CastEndTimeSeconds);
				if (Director)
				{
					Director->StartMassCastLoop(*Profile, Caster, Origin, Support.CastEndTimeSeconds - Now);
				}
			}
		}
	});

	int32 RaisedCount = 0;
	TSet<FMassEntityHandle> SuccessfulCasters;
	for (const FRequestedRaise& Raise : RequestedRaises)
	{
		if (!TryRaise(EntityManager, Context, Raise, Now))
		{
			continue;
		}
		++RaisedCount;
		bool bAlreadyPlayed = false;
		SuccessfulCasters.Add(Raise.Caster, &bAlreadyPlayed);
		if (!bAlreadyPlayed)
		{
			const auto* Monster = EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Raise.Caster);
			if (const UASMassMonsterAudioProfile* Profile = Monster ? Monster->AudioProfile.Get() : nullptr;
				Profile && Profile->ReviveSuccessSound)
			{
				auto& Health = EntityManager.GetFragmentDataChecked<FASMassMonsterHealthFragment>(Raise.Caster);
				++Health.ReviveAudio.ReviveSuccessSequence;
				Profile->PlayEventAtLocation(World, EASMassMonsterAudioEvent::ReviveSuccess, Raise.Origin);
			}
		}
	}
	if (RaisedCount > 0)
	{
		if (AASGameMode* GameMode = World->GetAuthGameMode<AASGameMode>())
		{
			GameMode->ReportWaveSpawned(RaisedCount);
		}
	}
}
