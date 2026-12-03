#include "Mass/Monster/Processors/ASMassMonsterSuicideAttackProcessor.h"

#include "Characters/Enemy/ASMonsterAttackIndicatorActor.h"
#include "Engine/World.h"
#include "Mass/Monster/Combat/ASMassMonsterDamageBridge.h"
#include "Mass/Monster/Data/ASMassMonsterAudioProfile.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterDeathExplosionFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterDeathProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterSuicideAttackProcessor)

namespace
{
	AASMonsterAttackIndicatorActor* SpawnExplosionIndicator(UWorld& World,
		const FASMassMonsterDeathExplosionConfigFragment& Config, const FVector& Origin)
	{
		if (!Config.IndicatorClass)
		{
			return nullptr;
		}

		const FTransform Transform(FRotator::ZeroRotator, Origin);
		AASMonsterAttackIndicatorActor* Indicator = World.SpawnActorDeferred<AASMonsterAttackIndicatorActor>(
			Config.IndicatorClass, Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Indicator)
		{
			Indicator->InitializeIndicator(EASMonsterAttackIndicatorShape::Circle, Config.Radius, 0.0f, 0.0f, Config.Delay);
			Indicator->FinishSpawning(Transform);
		}
		return Indicator;
	}
}

UASMassMonsterSuicideAttackProcessor::UASMassMonsterSuicideAttackProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Tasks;
	ExecutionOrder.ExecuteAfter.Add(UASMassMonsterDeathProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UASMassMonsterSuicideAttackProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterDeathExplosionRuntimeFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterDeathExplosionConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::Optional);
	EntityQuery.AddTagRequirement<FASMassMonsterDeadTag>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterPendingDestroyTag>(EMassFragmentPresence::None);
}

void UASMassMonsterSuicideAttackProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterSuicideAttackProcessor);
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassMonsterSuicideAttackProcessor);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const UASMonsterTargetSubsystem* TargetSubsystem = World->GetSubsystem<UASMonsterTargetSubsystem>();
	const double Now = World->GetTimeSeconds();
	TArray<FASTargetSnapshot> Targets;
	EntityQuery.ForEachEntityChunk(Context, [World, TargetSubsystem, Now, &Targets](FMassExecutionContext& Context)
	{
		const auto Transforms = Context.GetFragmentView<FTransformFragment>();
		const auto Explosions = Context.GetMutableFragmentView<FASMassMonsterDeathExplosionRuntimeFragment>();
		const auto& Config = Context.GetConstSharedFragment<FASMassMonsterDeathExplosionConfigFragment>();
		const FASMassMonsterConfigFragment* MonsterConfig = Context.GetConstSharedFragmentPtr<FASMassMonsterConfigFragment>();

		for (FMassExecutionContext::FEntityIterator It = Context.CreateEntityIterator(); It; ++It)
		{
			FASMassMonsterDeathExplosionRuntimeFragment& Explosion = Explosions[It];
			if (Explosion.ExplosionTimeSeconds < 0.0)
			{
				Explosion.Origin = Transforms[It].GetTransform().GetLocation();
				Explosion.ExplosionTimeSeconds = Now + Config.Delay;
				Explosion.Indicator = SpawnExplosionIndicator(*World, Config, Explosion.Origin);
				if (MonsterConfig && MonsterConfig->AudioProfile)
				{
					MonsterConfig->AudioProfile->PlaySuicideWarningAtLocation(World, Explosion.Origin, Config.Delay);
					MonsterConfig->AudioProfile->PlaySuicideExplosionAtLocation(World, Explosion.Origin, Config.Delay);
				}
				continue;
			}
			if (Now < Explosion.ExplosionTimeSeconds)
			{
				continue;
			}

			if (AASMonsterAttackIndicatorActor* Indicator = Explosion.Indicator.Get())
			{
				Indicator->FinishWithImpact(Config.ImpactVFX, Config.ImpactVFXActorClass,
					Config.ImpactVFXScale, Config.ImpactVFXActorLifetime);
			}
			if (TargetSubsystem && Config.Damage > 0.0f)
			{
				TargetSubsystem->FindTargetsInRange(Explosion.Origin, Config.Radius,
					EASMonsterTargetCapability::None, Targets);
				for (const FASTargetSnapshot& Target : Targets)
				{
					if (!Target.bAttackable || !Target.Actor.IsValid()
						|| !EnumHasAnyFlags(Target.Capabilities,
							EASMonsterTargetCapability::PrimaryTarget | EASMonsterTargetCapability::BlockingTarget))
					{
						continue;
					}

					FASCombatImpactContext Impact;
					Impact.Preset = Config.ImpactPreset;
					Impact.HitLocation = Target.Location;
					Impact.HitDirection = (Target.Location - Explosion.Origin).GetSafeNormal2D();
					ASMassMonsterDamage::ApplyToActor(Target.Actor.Get(), Config.Damage,
						Explosion.Origin, Target.Location, nullptr, Impact);
				}
			}

			Context.Defer().DestroyEntity(Context.GetEntity(It));
		}
	});
}
