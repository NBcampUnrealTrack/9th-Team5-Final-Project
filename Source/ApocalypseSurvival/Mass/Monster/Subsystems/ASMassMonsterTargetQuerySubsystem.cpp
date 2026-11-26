#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"

#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Engine/World.h"
#include "MapSystem/Vision/ASFogOfWarManager.h"
#include "MapSystem/Vision/ASVisionWorldSubsystem.h"
#include "MapSystem/Zone/ASMapDefinition.h"
#include "MapSystem/Zone/ASMapFunctionLibrary.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntitySubsystem.h"
#include "MassExecutionContext.h"
#include "MassReplicationFragments.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterTargetQuerySubsystem)

bool UASMassMonsterTargetQuerySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UASMassMonsterTargetQuerySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UMassEntitySubsystem>();
	EntitySubsystem = GetWorld() ? GetWorld()->GetSubsystem<UMassEntitySubsystem>() : nullptr;
}

void UASMassMonsterTargetQuerySubsystem::SetBodySnapshot(TArray<FBodySnapshotEntry>&& Bodies)
{
	check(IsInGameThread());
	BodySnapshot = MoveTemp(Bodies);
}

void UASMassMonsterTargetQuerySubsystem::ForEachVisibleMonsterTypeInRange(const FVector& Origin,
	const float Radius, TFunctionRef<void(const UDataAsset&)> Visitor) const
{
	if (!EntitySubsystem) return;
	FMassEntityManager& Manager = EntitySubsystem->GetMutableEntityManager();
	if (Manager.IsProcessing()) return;

	FMassEntityQuery Query(Manager.AsShared());
	Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	if (GetWorld()->GetNetMode() == NM_Client)
		Query.AddTagRequirement<FASMassMonsterClientReplicaTag>(EMassFragmentPresence::All);

	TSet<const UDataAsset*> Found;
	const double RadiusSquared = FMath::Square(static_cast<double>(Radius));
	FMassExecutionContext Context(Manager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const auto& Config = Chunk.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const UDataAsset* Definition = Config.SourceMonsterDefinition.Get();
		if (!Definition) Definition = Config.StatDefinition.Get();
		if (!Definition || Found.Contains(Definition)) return;

		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Health = Chunk.GetFragmentView<FASMassMonsterHealthFragment>();
		const auto Fog = Chunk.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		for (auto Entity = Chunk.CreateEntityIterator(); Entity; ++Entity)
		{
			if (Health[Entity].CurrentHealth > 0.0f && Fog[Entity].bInitialized && Fog[Entity].bVisibleToLocalTeam
				&& FVector::DistSquared(Origin, Transforms[Entity].GetTransform().GetLocation()) <= RadiusSquared)
			{
				Found.Add(Definition);
				break;
			}
		}
	});
	for (const UDataAsset* Definition : Found) Visitor(*Definition);
}

bool UASMassMonsterTargetQuerySubsystem::FindBodyContact(const ASMassMonsterBodyCollision::FBody& Mover,
	const FVector& Delta, double& InOutTime, FVector& OutNormal) const
{
	check(IsInGameThread());
	bool bHit = false;
	for (const FBodySnapshotEntry& Entry : BodySnapshot)
	{
		if (ASMassMonsterBodyCollision::FindContact(Mover, Delta, Entry.Body, InOutTime, OutNormal))
		{
			bHit = true;
		}
	}
	return bHit;
}

bool UASMassMonsterTargetQuerySubsystem::FindVisibleBodyContact(const ASMassMonsterBodyCollision::FBody& Mover,
	const FVector& Delta, double& InOutTime, FVector& OutNormal) const
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterFindVisibleBodyContact);
	bool bFilterByTeamVisibility = false;
	if (!CanReadVisibleBodies(bFilterByTeamVisibility))
	{
		return false;
	}
	if (!bFilterByTeamVisibility)
	{
		return FindBodyContact(Mover, Delta, InOutTime, OutNormal);
	}

	bool bHit = false;
	for (const FBodySnapshotEntry& Entry : BodySnapshot)
	{
		if (Entry.bVisibleToLocalTeam
			&& ASMassMonsterBodyCollision::FindContact(Mover, Delta, Entry.Body, InOutTime, OutNormal))
		{
			bHit = true;
		}
	}
	return bHit;
}

bool UASMassMonsterTargetQuerySubsystem::CanReadVisibleBodies(bool& bFilterByTeamVisibility) const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || BodySnapshot.IsEmpty())
	{
		return false;
	}

	const UASVisionWorldSubsystem* Vision = UASVisionWorldSubsystem::Get(World);
	const AASFogOfWarManager* FogManager = Vision ? Vision->GetFogOfWarManager() : nullptr;
	if (!FogManager)
	{
		const UASMapDefinition* Map = UASMapFunctionLibrary::GetMapDefinition(World);
		// The replicated map definition and fog manager can arrive in different frames.
		const bool bAwaitingFog = Map ? Map->VisionDefinition != nullptr
			: World->GetNetMode() == NM_Client && UASMapFunctionLibrary::LevelHasMapZones(World);
		return !bAwaitingFog;
	}
	bFilterByTeamVisibility = true;
	return FogManager->HasLocalVisionMask();
}

bool UASMassMonsterTargetQuerySubsystem::HasVisibleBodyContactDuringTurn(const ASMassMonsterBodyCollision::FBody& Mover,
	TConstArrayView<FVector> Steps, double StepSeconds) const
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterPredictVisibleBodyContact);
	bool bFilterByTeamVisibility = false;
	if (!CanReadVisibleBodies(bFilterByTeamVisibility))
	{
		return false;
	}

	double PlayerTravel = 0.0;
	for (const FVector& Step : Steps)
	{
		PlayerTravel += Step.Size2D();
	}
	const double Horizon = Steps.Num() * StepSeconds;
	for (const FBodySnapshotEntry& Entry : BodySnapshot)
	{
		if (bFilterByTeamVisibility && !Entry.bVisibleToLocalTeam)
		{
			continue;
		}
		const double MonsterTravel = Entry.SteeringVelocity.Size2D() * FMath::Min(Horizon, static_cast<double>(Entry.SteeringSeconds));
		if (FVector::DistSquared2D(Mover.Base, Entry.Body.Base)
			> FMath::Square(Mover.Radius + Entry.Body.Radius + PlayerTravel + MonsterTravel))
		{
			continue;
		}

		ASMassMonsterBodyCollision::FBody Player = Mover;
		ASMassMonsterBodyCollision::FBody Blocker = Entry.Body;
		double RemainingSteering = Entry.SteeringSeconds;
		for (const FVector& Step : Steps)
		{
			const double MovingSeconds = FMath::Min(StepSeconds, RemainingSteering);
			const FVector BlockerStep = FVector(Entry.SteeringVelocity) * MovingSeconds;
			double ContactTime = 1.0;
			FVector Normal;
			if (ASMassMonsterBodyCollision::FindContact(Player, Step - BlockerStep, Blocker, ContactTime, Normal))
			{
				return true;
			}
			Player.Base += Step;
			Blocker.Base += BlockerStep;
			RemainingSteering -= MovingSeconds;
		}
	}
	return false;
}

bool UASMassMonsterTargetQuerySubsystem::HasContactWithGoalOccupant(const ASMassMonsterBodyCollision::FBody& Mover,
	const FVector& Delta, const ASMassMonsterBodyCollision::FBody& Goal) const
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(ASMassMonsterHasContactWithGoalOccupant);

	for (const FBodySnapshotEntry& Entry : BodySnapshot)
	{
		const ASMassMonsterBodyCollision::FBody& Body = Entry.Body;
		if (Goal.Base.Z < Body.Base.Z + Body.Height && Body.Base.Z < Goal.Base.Z + Goal.Height
			&& FVector::DistSquared2D(Goal.Base, Body.Base) < FMath::Square(Goal.Radius + Body.Radius))
		{
			double ContactTime = 1.0;
			FVector Normal;
			if (ASMassMonsterBodyCollision::FindContact(Mover, Delta, Body, ContactTime, Normal))
			{
				return true;
			}
		}
	}
	return false;
}

bool UASMassMonsterTargetQuerySubsystem::FindBestAliveMonsterTarget(
	const FVector& SearchOrigin,
	const float SearchRadius,
	const FVector& PreferredLocation,
	const bool bRequireVisibleToLocalTeam,
	uint64& OutTargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutTargetId = 0;
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;

	const UWorld* World = GetWorld();
	if (!World || SearchRadius < 0.0f)
	{
		return false;
	}

	if (World->GetNetMode() == NM_Client)
	{
		return FindBestClientReplicaTarget(SearchOrigin, SearchRadius, PreferredLocation,
			bRequireVisibleToLocalTeam, OutTargetId, OutLocation, OutHitRadius);
	}

	const UASMassMonsterSubsystem* ServerMonsters = World->GetSubsystem<UASMassMonsterSubsystem>();
	return ServerMonsters && ServerMonsters->FindBestAliveMonsterTarget(SearchOrigin, SearchRadius,
		PreferredLocation, OutTargetId, OutLocation, OutHitRadius);
}

bool UASMassMonsterTargetQuerySubsystem::GetAliveMonsterTarget(
	const uint64 TargetId,
	const bool bRequireVisibleToLocalTeam,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;

	const UWorld* World = GetWorld();
	if (!World || TargetId == 0)
	{
		return false;
	}

	if (World->GetNetMode() == NM_Client)
	{
		return GetAliveClientReplicaTarget(TargetId, bRequireVisibleToLocalTeam,
			OutLocation, OutHitRadius);
	}

	const UASMassMonsterSubsystem* ServerMonsters = World->GetSubsystem<UASMassMonsterSubsystem>();
	return ServerMonsters && ServerMonsters->GetAliveMonsterTarget(TargetId, OutLocation, OutHitRadius);
}

bool UASMassMonsterTargetQuerySubsystem::GetMassNetworkId(
	const uint64 TargetId,
	uint32& OutMassNetworkId) const
{
	OutMassNetworkId = 0;
	if (!EntitySubsystem || TargetId == 0)
	{
		return false;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	if (EntityManager.IsProcessing())
	{
		return false;
	}

	const FMassEntityHandle Entity = FMassEntityHandle::FromNumber(TargetId);
	if (!EntityManager.IsEntityValid(Entity))
	{
		return false;
	}

	const FMassNetworkIDFragment* NetworkId =
		EntityManager.GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
	if (!NetworkId || !NetworkId->NetID.IsValid())
	{
		return false;
	}

	OutMassNetworkId = NetworkId->NetID.GetValue();
	return true;
}

bool UASMassMonsterTargetQuerySubsystem::GetAliveMonsterTargetByNetworkId(
	const uint32 MassNetworkId,
	uint64& OutTargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutTargetId = 0;
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;

	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || MassNetworkId == 0)
	{
		return false;
	}

	const UASMassMonsterSubsystem* ServerMonsters = World->GetSubsystem<UASMassMonsterSubsystem>();
	return ServerMonsters && ServerMonsters->GetAliveMonsterTargetByNetworkId(
		MassNetworkId, OutTargetId, OutLocation, OutHitRadius);
}

bool UASMassMonsterTargetQuerySubsystem::FindBestClientReplicaTarget(
	const FVector& SearchOrigin,
	const float SearchRadius,
	const FVector& PreferredLocation,
	const bool bRequireVisibleToLocalTeam,
	uint64& OutTargetId,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutTargetId = 0;
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;
	if (!EntitySubsystem)
	{
		return false;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	if (EntityManager.IsProcessing())
	{
		return false;
	}

	float BestPreferredDistanceSquared = TNumericLimits<float>::Max();
	float BestOriginDistanceSquared = TNumericLimits<float>::Max();
	FMassEntityQuery Query(EntityManager.AsShared());
	Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterHealthFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddRequirement<FASMassMonsterFogVisibilityFragment>(EMassFragmentAccess::ReadOnly,
		EMassFragmentPresence::Optional);
	Query.AddConstSharedRequirement<FASMassMonsterConfigFragment>(EMassFragmentPresence::All);
	Query.AddTagRequirement<FASMassMonsterClientReplicaTag>(EMassFragmentPresence::All);

	FMassExecutionContext Context(EntityManager, 0.0f, false);
	Query.ForEachEntityChunk(Context, [SearchOrigin, SearchRadius, PreferredLocation,
		bRequireVisibleToLocalTeam, &OutTargetId, &OutLocation, &OutHitRadius,
		&BestPreferredDistanceSquared, &BestOriginDistanceSquared](FMassExecutionContext& QueryContext)
	{
		const TConstArrayView<FTransformFragment> Transforms =
			QueryContext.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FASMassMonsterHealthFragment> Healths =
			QueryContext.GetFragmentView<FASMassMonsterHealthFragment>();
		const TConstArrayView<FASMassMonsterFogVisibilityFragment> FogStates =
			QueryContext.GetFragmentView<FASMassMonsterFogVisibilityFragment>();
		const FASMassMonsterConfigFragment& Config =
			QueryContext.GetConstSharedFragment<FASMassMonsterConfigFragment>();
		const float HitRadius = FMath::Max(0.0f, Config.HitRadius);

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			if (Healths[EntityIt].CurrentHealth <= 0.0f)
			{
				continue;
			}

			if (bRequireVisibleToLocalTeam
				&& (FogStates.IsEmpty() || !FogStates[EntityIt].bInitialized
					|| !FogStates[EntityIt].bVisibleToLocalTeam))
			{
				continue;
			}

			const FVector Location = Transforms[EntityIt].GetTransform().GetLocation();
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

			const FMassEntityHandle Entity = QueryContext.GetEntity(EntityIt);
			OutTargetId = Entity.AsNumber();
			OutLocation = Location;
			OutHitRadius = HitRadius;
			BestPreferredDistanceSquared = PreferredDistanceSquared;
			BestOriginDistanceSquared = OriginDistanceSquared;
		}
	});

	return OutTargetId != 0;
}

bool UASMassMonsterTargetQuerySubsystem::GetAliveClientReplicaTarget(
	const uint64 TargetId,
	const bool bRequireVisibleToLocalTeam,
	FVector& OutLocation,
	float& OutHitRadius) const
{
	OutLocation = FVector::ZeroVector;
	OutHitRadius = 0.0f;
	if (!EntitySubsystem)
	{
		return false;
	}

	FMassEntityManager& EntityManager = EntitySubsystem->GetMutableEntityManager();
	if (EntityManager.IsProcessing())
	{
		return false;
	}

	const FMassEntityHandle Entity = FMassEntityHandle::FromNumber(TargetId);
	if (!EntityManager.IsEntityValid(Entity))
	{
		return false;
	}

	const FASMassMonsterHealthFragment* Health =
		EntityManager.GetFragmentDataPtr<FASMassMonsterHealthFragment>(Entity);
	const FTransformFragment* Transform = EntityManager.GetFragmentDataPtr<FTransformFragment>(Entity);
	const FASMassMonsterConfigFragment* Config =
		EntityManager.GetConstSharedFragmentDataPtr<FASMassMonsterConfigFragment>(Entity);
	const FASMassMonsterFogVisibilityFragment* FogState =
		EntityManager.GetFragmentDataPtr<FASMassMonsterFogVisibilityFragment>(Entity);
	if (!Health || Health->CurrentHealth <= 0.0f || !Transform || !Config)
	{
		return false;
	}

	if (bRequireVisibleToLocalTeam
		&& (!FogState || !FogState->bInitialized || !FogState->bVisibleToLocalTeam))
	{
		return false;
	}

	OutLocation = Transform->GetTransform().GetLocation();
	OutHitRadius = FMath::Max(0.0f, Config->HitRadius);
	return true;
}
