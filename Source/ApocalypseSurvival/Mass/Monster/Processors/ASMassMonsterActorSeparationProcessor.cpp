#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"

#include "Characters/ASCharacterBase.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "Mass/Monster/Crowd/ASMassCrowdObstacles.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Data/ASMassMonsterTags.h"
#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "MassCommonFragments.h"
#include "MassCommonTypes.h"
#include "MassExecutionContext.h"
#include "Movement/MassMovementProcessors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterActorSeparationProcessor)

bool UASMassMonsterActorSeparationProcessor::TryMakeObstacle(
	const FASTargetSnapshot& Snapshot, FASCrowdObstacle& OutObstacle)
{
	const AActor* Actor = Snapshot.Actor.Get();
	const UPrimitiveComponent* RootPrimitive = Actor
		? Cast<UPrimitiveComponent>(Actor->GetRootComponent())
		: nullptr;
	if (!IsValid(Actor) || Actor->IsA<AASCharacterBase>() || !RootPrimitive
		|| RootPrimitive->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
	{
		return false;
	}

	OutObstacle = FASCrowdObstacle();
	OutObstacle.Center = FVector2D(RootPrimitive->GetComponentLocation());
	OutObstacle.StableHash = GetTypeHash(Snapshot.Handle);
	if (const UBoxComponent* Box = Cast<UBoxComponent>(RootPrimitive))
	{
		const FVector Extent = Box->GetScaledBoxExtent();
		OutObstacle.bIsBox = true;
		OutObstacle.BoxHalfExtent = FVector2D(FMath::Max(1.0f, Extent.X), FMath::Max(1.0f, Extent.Y));
		OutObstacle.YawRadians = FMath::DegreesToRadians(Box->GetComponentRotation().Yaw);
		OutObstacle.Rotation = FQuat(FVector::UpVector, OutObstacle.YawRadians);
	}
	else
	{
		OutObstacle.Radius = FMath::Max(1.0f, Snapshot.HitRadius);
	}
	return true;
}

UASMassMonsterActorSeparationProcessor::UASMassMonsterActorSeparationProcessor()
	: EntityQuery(*this)
{
	bAutoRegisterWithProcessingPhases = true;
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::Movement;
	ExecutionOrder.ExecuteAfter.Add(UMassApplyMovementProcessor::StaticClass()->GetFName());
}

void UASMassMonsterActorSeparationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FAgentRadiusFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterBehaviorFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FASMassMonsterHitReactionFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	EntityQuery.AddTagRequirement<FASMassMonsterTag>(EMassFragmentPresence::All);
}

void UASMassMonsterActorSeparationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	check(IsInGameThread());
	UWorld* World = Context.GetWorld();
	if (!World)
	{
		return;
	}

	TArray<FASCrowdObstacle> Obstacles;
	if (const UASMonsterTargetSubsystem* TargetSubsystem = World->GetSubsystem<UASMonsterTargetSubsystem>())
	{
		TArray<FASTargetSnapshot> BlockingTargets;
		TargetSubsystem->GetTargetsWithCapabilities(
			EASMonsterTargetCapability::BlockingTarget, BlockingTargets);
		Obstacles.Reserve(BlockingTargets.Num());
		for (const FASTargetSnapshot& Snapshot : BlockingTargets)
		{
			FASCrowdObstacle Obstacle;
			if (TryMakeObstacle(Snapshot, Obstacle))
			{
				Obstacles.Add(Obstacle);
			}
		}
	}

	if (Obstacles.IsEmpty())
	{
		return;
	}

	const float Padding = GetSeparationPadding();
	const float MaxCorrection = FMath::Max(1.0f, MaxCorrectionPerFrame);
	const double CurrentTime = World->GetTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [&Obstacles, Padding, MaxCorrection, CurrentTime](FMassExecutionContext& Context)
	{
		const TArrayView<FTransformFragment> Transforms = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FAgentRadiusFragment> Radii = Context.GetFragmentView<FAgentRadiusFragment>();
		const TConstArrayView<FASMassMonsterBehaviorFragment> Behaviors = Context.GetFragmentView<FASMassMonsterBehaviorFragment>();
		const TConstArrayView<FASMassMonsterHealthFragment> Healths = Context.GetFragmentView<FASMassMonsterHealthFragment>();
		const TConstArrayView<FASMassMonsterCombatFragment> Combats = Context.GetFragmentView<FASMassMonsterCombatFragment>();
		const TConstArrayView<FASMassMonsterHitReactionFragment> HitReactions = Context.GetFragmentView<FASMassMonsterHitReactionFragment>();
		const FASMassMonsterConfigFragment& Config = Context.GetConstSharedFragment<FASMassMonsterConfigFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const bool bIgnoresSeparation =
				(Config.AttackPattern == EASMassMonsterAttackPattern::RangedProjectile
					&& ASMassMonsterRanged::IsMovementLocked(Combats[EntityIt], CurrentTime))
				|| (Config.AttackPattern == EASMassMonsterAttackPattern::Charge
					&& (Combats[EntityIt].AttackState == EASMassMonsterAttackState::Windup
						|| Combats[EntityIt].AttackState == EASMassMonsterAttackState::Executing));
			if (Behaviors[EntityIt].State == EASMassMonsterState::Dead || Healths[EntityIt].bIncapacitated
				|| bIgnoresSeparation || HitReactions[EntityIt].IsControlActive(CurrentTime))
			{
				continue;
			}

			FTransform& Transform = Transforms[EntityIt].GetMutableTransform();
			const FVector AgentLocation = Transform.GetLocation();
			const float AgentRadius = FMath::Max(1.0f, Radii[EntityIt].Radius);
			const uint32 EntityHash = GetTypeHash(Context.GetEntity(EntityIt));
			FVector Correction = FVector::ZeroVector;

			for (const FASCrowdObstacle& Obstacle : Obstacles)
			{
				Correction += ASMassCrowdObstacles::CalculateCorrection(
					Obstacle, EntityHash, AgentLocation, AgentRadius, Padding);
			}

			Correction.Z = 0.0f;
			Transform.SetLocation(AgentLocation + Correction.GetClampedToMaxSize(MaxCorrection));
		}
	});
}
