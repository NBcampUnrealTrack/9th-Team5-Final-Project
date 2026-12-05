#include "Mass/Monster/Subsystems/ASMassMonsterTargetQuerySubsystem.h"

#include "Characters/Enemy/Data/ASMonsterDefinition.h"
#include "Characters/Enemy/Data/ASMonsterStatDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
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
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Presentation/ASMassMonsterPresentationTypes.h"
#include "Mass/Monster/Replication/ASMassMonsterClientInterpolationFragment.h"
#include "Mass/Monster/Subsystems/ASMassMonsterSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterTargetQuerySubsystem)

namespace
{
	bool BodiesOverlap(const ASMassMonsterBodyCollision::FBody& A, const ASMassMonsterBodyCollision::FBody& B)
	{
		return A.Base.Z < B.Base.Z + B.Height && B.Base.Z < A.Base.Z + A.Height
			&& FVector::DistSquared2D(A.Base, B.Base) < FMath::Square(static_cast<double>(A.Radius + B.Radius));
	}
}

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
	BodyCellSize = FMath::Max(1.0f, GetDefault<UASMassCrowdSettings>()->CellSize);
}

FIntPoint UASMassMonsterTargetQuerySubsystem::BodyCell(const FVector& Position) const
{
	return FIntPoint(FMath::FloorToInt(Position.X / BodyCellSize), FMath::FloorToInt(Position.Y / BodyCellSize));
}

double UASMassMonsterTargetQuerySubsystem::FProneBody::DistanceToFootprint(const FVector& Position) const
{
	const FVector2D Local(Rotation.UnrotateVector(Position - Base));
	const FVector2D Closest(FMath::Clamp(Local.X, FootprintMin.X, FootprintMax.X),
		FMath::Clamp(Local.Y, FootprintMin.Y, FootprintMax.Y));
	return (Local - Closest).Size();
}

void UASMassMonsterTargetQuerySubsystem::SetBodySnapshot(TArray<FBodySnapshotEntry>&& Bodies, TArray<FProneBody>&& Prone)
{
	check(IsInGameThread());
	BodySnapshot = MoveTemp(Bodies);
	ProneBodies = MoveTemp(Prone);
	UprightBodyCells.Reset();
	ProneBodyCells.Reset();
	MaxUprightRadius = 0.0f;
	MaxProneReach = 0.0;
	if (ProneBodies.IsEmpty())
	{
		return;
	}

	for (int32 Index = 0; Index < BodySnapshot.Num(); ++Index)
	{
		const auto& Body = BodySnapshot[Index].Body;
		UprightBodyCells.Add(BodyCell(Body.Base), Index);
		MaxUprightRadius = FMath::Max(MaxUprightRadius, Body.Radius);
	}
	for (int32 Index = 0; Index < ProneBodies.Num(); ++Index)
	{
		const FProneBody& Body = ProneBodies[Index];
		ProneBodyCells.Add(BodyCell(Body.Base), Index);
		const FVector2D Reach(FMath::Max(FMath::Abs(Body.FootprintMin.X), FMath::Abs(Body.FootprintMax.X)),
			FMath::Max(FMath::Abs(Body.FootprintMin.Y), FMath::Abs(Body.FootprintMax.Y)));
		MaxProneReach = FMath::Max(MaxProneReach, Reach.Size());
	}
}

float UASMassMonsterTargetQuerySubsystem::GetProneTraversalLift(const ASMassMonsterBodyCollision::FBody& Mover) const
{
	if (ProneBodies.IsEmpty() || Mover.Radius <= UE_SMALL_NUMBER)
	{
		return 0.0f;
	}

	const double Reach = MaxProneReach + Mover.Radius + Mover.Radius;
	const FVector Search(Reach, Reach, 0.0);
	const FIntPoint Min = BodyCell(Mover.Base - Search);
	const FIntPoint Max = BodyCell(Mover.Base + Search);
	float Lift = 0.0f;
	for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
	{
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			const FIntPoint Cell(X, Y);
			for (auto It = ProneBodyCells.CreateConstKeyIterator(Cell); It; ++It)
			{
				const FProneBody& Body = ProneBodies[It.Value()];
				const FVector Delta = Mover.Base - Body.Base;
				if (Delta.Z < -Mover.Radius || Delta.Z >= Body.Height)
				{
					continue;
				}
				const double Distance = Body.DistanceToFootprint(Mover.Base) - Mover.Radius;
				const double Alpha = 1.0 - FMath::Clamp(Distance / Mover.Radius, 0.0, 1.0);
				// Full clearance while the mover overlaps the prone bounds. Ease onto it before contact.
				Lift = FMath::Max(Lift, static_cast<float>((Body.Height - Delta.Z) * FMath::SmoothStep(0.0, 1.0, Alpha)));
			}
		}
	}
	return Lift;
}

bool UASMassMonsterTargetQuerySubsystem::IsStandingBodyOccupied(const ASMassMonsterBodyCollision::FBody& Standing,
	const FMassEntityHandle Entity) const
{
	const auto OverlapsOther = [&Standing, Entity](const FBodySnapshotEntry& Entry)
	{
		return Entry.Entity != Entity && BodiesOverlap(Standing, Entry.Body);
	};
	if (ProneBodies.IsEmpty())
	{
		return BodySnapshot.ContainsByPredicate(OverlapsOther);
	}

	const double Reach = Standing.Radius + MaxUprightRadius;
	const FVector Search(Reach, Reach, 0.0);
	const FIntPoint Min = BodyCell(Standing.Base - Search);
	const FIntPoint Max = BodyCell(Standing.Base + Search);
	for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
	{
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			const FIntPoint Cell(X, Y);
			for (auto It = UprightBodyCells.CreateConstKeyIterator(Cell); It; ++It)
			{
				if (OverlapsOther(BodySnapshot[It.Value()]))
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool UASMassMonsterTargetQuerySubsystem::HasHigherProneBodyOverlap(const ASMassMonsterBodyCollision::FBody& Standing,
	const FMassEntityHandle Entity, const double DownedStartTimeSeconds) const
{
	if (ProneBodies.IsEmpty())
	{
		return false;
	}

	// On the same floor, a later fall goes on top. The local handle breaks simultaneous falls.
	const auto HasPriority = [&Standing, Entity, DownedStartTimeSeconds](const FProneBody& Body)
	{
		if (Body.Base.Z != Standing.Base.Z)
		{
			return Body.Base.Z > Standing.Base.Z;
		}
		if (Body.DownedStartTimeSeconds != DownedStartTimeSeconds)
		{
			return Body.DownedStartTimeSeconds > DownedStartTimeSeconds;
		}
		return Body.Entity.AsNumber() > Entity.AsNumber();
	};
	const double Reach = Standing.Radius + MaxProneReach;
	const FVector Search(Reach, Reach, 0.0);
	const FIntPoint Min = BodyCell(Standing.Base - Search);
	const FIntPoint Max = BodyCell(Standing.Base + Search);
	for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
	{
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			const FIntPoint Cell(X, Y);
			for (auto It = ProneBodyCells.CreateConstKeyIterator(Cell); It; ++It)
			{
				const FProneBody& Body = ProneBodies[It.Value()];
				if (Body.Entity != Entity && Standing.Base.Z < Body.Base.Z + Body.Height
					&& Body.Base.Z < Standing.Base.Z + Standing.Height
					&& HasPriority(Body)
					&& Body.DistanceToFootprint(Standing.Base) < Standing.Radius)
				{
					return true;
				}
			}
		}
	}
	return false;
}

bool UASMassMonsterTargetQuerySubsystem::TryReserveStandingSpace(const FMassEntityHandle Entity,
	const ASMassMonsterBodyCollision::FBody& Standing, const FTransform& Transform,
	const FASMassMonsterProneTraversalConfigFragment* Profile, const double DownedStartTimeSeconds)
{
	check(IsInGameThread());
	using ASMassMonsterBodyCollision::FBody;
	TArray<FBody, TInlineAllocator<8>> Reservation;
	ASMassMonsterProneTraversal::ForEachStandingReservation(Standing, Transform, Profile,
		[&Reservation](const FBody& Body) { Reservation.Add(Body); });
	for (const FBody& Body : Reservation)
	{
		if (IsStandingBodyOccupied(Body, Entity) || HasHigherProneBodyOverlap(Body, Entity, DownedStartTimeSeconds))
		{
			return false;
		}
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		const ACharacter* Player = Controller ? Cast<ACharacter>(Controller->GetPawn()) : nullptr;
		const UCapsuleComponent* Capsule = Player ? Player->GetCapsuleComponent() : nullptr;
		if (!Capsule || !Player->GetActorEnableCollision() || !Capsule->IsQueryCollisionEnabled())
		{
			continue;
		}
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		const FBody PlayerBody{Capsule->GetComponentLocation() - FVector(0.0, 0.0, HalfHeight),
			Capsule->GetScaledCapsuleRadius(), HalfHeight + HalfHeight};
		if (Reservation.ContainsByPredicate([&PlayerBody](const FBody& Body) { return BodiesOverlap(Body, PlayerBody); }))
		{
			return false;
		}
	}

	for (const FBody& Body : Reservation)
	{
		const int32 Index = BodySnapshot.Add({Body, false, FVector3f::ZeroVector, 0.0f, Entity});
		if (!ProneBodies.IsEmpty())
		{
			UprightBodyCells.Add(BodyCell(Body.Base), Index);
			MaxUprightRadius = FMath::Max(MaxUprightRadius, Body.Radius);
		}
	}
	return true;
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
