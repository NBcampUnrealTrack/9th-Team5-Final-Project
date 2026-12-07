#include "Mass/Monster/Subsystems/ASMassMonsterEngagementSubsystem.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"
#include "Mass/Monster/Crowd/ASMassCrowdNavMeshBaker.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CsvProfiler.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ASMassMonsterEngagementSubsystem)

// Melee checks per frame: Checks, HeightOver60 (height gap over MaxGroundHeightDelta), SlopeReach (of those, allowed by the slope rule).
CSV_DEFINE_CATEGORY(MassMonsterMelee, true);

namespace
{
	TAutoConsoleVariable<int32> CVarMeleeSlopeReach(
		TEXT("as.Mass.MeleeSlopeReach"),
		1,
		TEXT("1: 높이 차가 60 cm를 넘어도 몬스터 네비메시가 끊김 없이 이어진 비탈이면 근접 공격을 허용한다. 0: 높이 차 60 cm를 넘으면 항상 막는다(이전 규칙)."),
		ECVF_Default);

	constexpr float BodySpacing = 8.0f;
	constexpr float ContactGap = 16.0f;
	constexpr float MaxGroundHeightDelta = 60.0f;
	constexpr double ProjectionInterval = 0.15;
	constexpr double ApproachLease = 1.5;
	constexpr double MaxControlHold = 0.65;
	constexpr double RetryDelay = 0.75;
	constexpr double FailedSlotAvoidance = 3.0;

	FVector GetGroundReference(const FASTargetSnapshot& Target)
	{
		FVector Ground = Target.Location;
		if (const ACharacter* Character = Cast<ACharacter>(Target.Actor.Get()))
		{
			if (const UCapsuleComponent* Capsule = Character->GetCapsuleComponent())
			{
				Ground.Z = Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
				return Ground;
			}
		}
		if (const AActor* Actor = Target.Actor.Get())
		{
			FVector BoundsOrigin;
			FVector BoundsExtent;
			Actor->GetActorBounds(true, BoundsOrigin, BoundsExtent);
			if (BoundsExtent.Z > 0.0)
			{
				Ground.Z = BoundsOrigin.Z - BoundsExtent.Z;
			}
		}
		return Ground;
	}

	bool HasClearWorldPath(const UWorld& World, const FVector& Origin, const FASTargetSnapshot& Target)
	{
		const FVector TargetGround = GetGroundReference(Target);
		const FVector Height(0.0, 0.0, 32.0);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MassMonsterMeleePath), false, Target.Actor.Get());
		FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		return !World.LineTraceTestByObjectType(Origin + Height, TargetGround + Height, Objects, Params);
	}

	// 2026-12-06: on steep banks a monster 2 m away is often more than MaxGroundHeightDelta higher or lower than the player,
	// so the height rule alone refused 37 % of close melee checks there. A larger gap is still a reach when the monster navmesh
	// runs unbroken from the monster's feet to the target's feet (a slope). Another floor (bridge above or below, cliff, roof)
	// blocks the ray or ends it on a different polygon (bIsRayEndInCorridor false).
	bool IsConnectedSlope(UWorld& World, const FVector& Origin, const FVector& TargetGround)
	{
		const ARecastNavMesh* NavMesh = ASMassCrowdNavMeshBaker::FindNavMesh(World);
		if (!NavMesh)
		{
			return false;
		}
		FVector Hit;
		FNavigationRaycastAdditionalResults Results;
		const bool bBlocked = ARecastNavMesh::NavMeshRaycast(NavMesh, Origin, TargetGround, Hit, &Results,
			NavMesh->GetDefaultQueryFilter());
		return !bBlocked && Results.bIsRayEndInCorridor;
	}

	float ArrivalDistance(const FASMassMonsterEngagementAgent& Agent)
	{
		return FMath::Clamp(Agent.Radius * 0.35f, 10.0f, 20.0f);
	}
}

int32 ASMassMonsterEngagement::CalculateSlotCount(const float RingRadius, const float RequiredSpacing)
{
	if (RingRadius <= 0.0f || RequiredSpacing <= 0.0f)
	{
		return 0;
	}
	if (RequiredSpacing > RingRadius * 2.0f)
	{
		return 1;
	}
	// Use the chord, so adjacent bodies actually fit in the ring at small slot counts.
	return FMath::FloorToInt(UE_PI / FMath::Asin(RequiredSpacing / (RingRadius * 2.0f)));
}

bool ASMassMonsterEngagement::BlocksAttack(const FVector& Origin, const FVector& End,
	const FVector& Body, const float BodyRadius)
{
	const FVector Segment = End - Origin;
	const double LengthSquared = Segment.SizeSquared2D();
	if (LengthSquared <= UE_SMALL_NUMBER)
	{
		return false;
	}
	const double Along = FVector::DotProduct(Body - Origin, FVector(Segment.X, Segment.Y, 0.0)) / LengthSquared;
	if (Along <= 0.0 || Along >= 1.0)
	{
		return false;
	}
	const FVector Closest = Origin + Segment * Along;
	return FMath::Abs(Body.Z - Closest.Z) <= MaxGroundHeightDelta
		&& FVector::DistSquared2D(Body, Closest) < FMath::Square(BodyRadius);
}

bool UASMassMonsterEngagementSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_Client;
}

bool UASMassMonsterEngagementSubsystem::RefreshRing(const FASTargetSnapshot& Target, const float AgentRadius,
	const float AgentHeight, const float AttackReach, const double Now, FTargetRing& Ring) const
{
	const float StandOff = FMath::Clamp(AttackReach, AgentRadius, AgentRadius + ContactGap);
	const float RingRadius = Target.HitRadius + StandOff;
	const int32 SlotCount = ASMassMonsterEngagement::CalculateSlotCount(RingRadius, AgentRadius * 2.0f + BodySpacing);
	const bool bLayoutChanged = Ring.Slots.Num() != SlotCount;
	if (bLayoutChanged || !FMath::IsNearlyEqual(RingRadius, Ring.Radius, 1.0f)
		|| !FMath::IsNearlyEqual(AgentRadius, Ring.AgentRadius, 1.0f)
		|| !FMath::IsNearlyEqual(AgentHeight, Ring.AgentHeight, 1.0f))
	{
		Ring.NextProjectionTime = 0.0;
		Ring.Radius = RingRadius;
		Ring.AgentRadius = AgentRadius;
		Ring.AgentHeight = AgentHeight;
		Ring.Slots.SetNum(SlotCount);
	}
	if (Now < Ring.NextProjectionTime)
	{
		return false;
	}
	Ring.NextProjectionTime = Now + ProjectionInterval;

	UWorld& World = *GetWorld();
	const UNavigationSystemV1* Navigation = UNavigationSystemV1::GetCurrent(&World);
	const FVector Ground = GetGroundReference(Target);
	FNavAgentProperties Props(Ring.AgentRadius, Ring.AgentHeight);
	Props.SetPreferredNavData(ARecastNavMesh::StaticClass());
	const ANavigationData* NavData = Navigation ? Navigation->GetNavDataForProps(Props, Ground) : nullptr;
	constexpr double ProjectionTolerance = 18.0;
	const FVector ProjectionExtent(ProjectionTolerance, ProjectionTolerance, MaxGroundHeightDelta);
	const bool bNeedsNavConnection = ASHasAllTargetCapabilities(Target.Capabilities,
		EASMonsterTargetCapability::PrimaryTarget);
	FNavLocation ProjectedTarget;
	const bool bTargetOnNavigation = !bNeedsNavConnection || (NavData
		&& Navigation->ProjectPointToNavigation(Ground, ProjectedTarget, ProjectionExtent, NavData));
	for (int32 Index = 0; Index < Ring.Slots.Num(); ++Index)
	{
		FSlot& Slot = Ring.Slots[Index];
		const double Angle = UE_TWO_PI * Index / SlotCount;
		const FVector Desired = Ground + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * Ring.Radius;
		FNavLocation Projected;
		FVector NavHit;
		Slot.bValid = bTargetOnNavigation && NavData
			&& Navigation->ProjectPointToNavigation(Desired, Projected, ProjectionExtent, NavData)
			&& FVector::DistSquared2D(Desired, Projected.Location) <= FMath::Square(ProjectionTolerance)
			&& FMath::Abs(Desired.Z - Projected.Location.Z) <= MaxGroundHeightDelta
			&& (!bNeedsNavConnection || !NavData->Raycast(Projected.Location, ProjectedTarget.Location,
				NavHit, NavData->GetDefaultQueryFilter()))
			&& HasClearWorldPath(World, Projected.Location, Target);
		if (Slot.bValid)
		{
			Slot.Location = Projected.Location;
		}
	}
	return bLayoutChanged;
}

bool UASMassMonsterEngagementSubsystem::CanReserve(const FTargetRing& Ring, const int32 SlotIndex,
	const FASMassMonsterEngagementAgent& Agent, const FASTargetSnapshot& Target, const bool bNewReservation) const
{
	const FSlot& Slot = Ring.Slots[SlotIndex];
	const float Distance = FVector::Dist2D(Slot.Location, Target.Location);
	if (!Slot.bValid || Slot.Occupant.IsSet() || Distance < Target.HitRadius + Agent.Radius
		|| Distance > Agent.AttackReach + Target.HitRadius)
	{
		return false;
	}

	const FVector Approach = (Agent.Location - Target.Location).GetSafeNormal2D();
	const FVector SlotDirection = (Slot.Location - Target.Location).GetSafeNormal2D();
	if (bNewReservation && !Approach.IsNearlyZero() && FVector::DotProduct(Approach, SlotDirection) < 0.5)
	{
		return false;
	}
	for (const FSlot& Other : Ring.Slots)
	{
		if (Other.Occupant.IsSet() && FVector::DistSquared2D(Other.Location, Slot.Location)
			< FMath::Square(Agent.Radius + Other.OccupantRadius + BodySpacing))
		{
			return false;
		}
	}
	return true;
}

void UASMassMonsterEngagementSubsystem::Update(const UASMonsterTargetSubsystem& Targets,
	const TConstArrayView<FASMassMonsterEngagementAgent> Agents, const double Now)
{
	struct FGroup
	{
		FASTargetSnapshot Snapshot;
		TArray<int32> Candidates;
		float Radius = 0.0f;
		float Height = 0.0f;
		float AttackReach = TNumericLimits<float>::Max();
	};

	Goals.Reset();
	Bodies.Reset(Agents.Num());
	Bodies.Append(Agents.GetData(), Agents.Num());
	TMap<FASTargetHandle, FGroup> Groups;
	TMap<FMassEntityHandle, FASTargetHandle> ActiveTargets;
	for (int32 Index = 0; Index < Agents.Num(); ++Index)
	{
		const FASMassMonsterEngagementAgent& Agent = Agents[Index];
		if (!Agent.Target.IsValid())
		{
			continue;
		}
		FGroup* Group = Groups.Find(Agent.Target);
		if (!Group)
		{
			Group = &Groups.Add(Agent.Target);
			Targets.ResolveTarget(Agent.Target, Group->Snapshot);
		}
		const FASTargetSnapshot& Target = Group->Snapshot;
		const float ApproachDistance = Target.HitRadius + Agent.AttackReach + FMath::Max(200.0f, Agent.Radius * 3.0f);
		if (!Target.bAlive || !Target.bAttackable || !Target.Actor.IsValid()
			|| FVector::DistSquared2D(Agent.Location, Target.Location) > FMath::Square(ApproachDistance))
		{
			continue;
		}
		ActiveTargets.Add(Agent.Entity, Agent.Target);
		Group->Candidates.Add(Index);
		Group->Radius = FMath::Max(Group->Radius, Agent.Radius);
		Group->Height = FMath::Max(Group->Height, Agent.Height);
		Group->AttackReach = FMath::Min(Group->AttackReach, Agent.AttackReach);
	}

	for (auto It = Leases.CreateIterator(); It; ++It)
	{
		const FASTargetHandle* Target = ActiveTargets.Find(It.Key());
		if (!Target || *Target != It.Value().Target)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = Retries.CreateIterator(); It; ++It)
	{
		const FASTargetHandle* Target = ActiveTargets.Find(It.Key());
		if (!Target || *Target != It.Value().Target || Now >= It.Value().AvoidUntil)
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = Rings.CreateIterator(); It; ++It)
	{
		const FGroup* Group = Groups.Find(It.Key());
		if (!Group || Group->Candidates.IsEmpty())
		{
			It.RemoveCurrent();
		}
	}

	for (auto& Pair : Groups)
	{
		FGroup& Group = Pair.Value;
		if (Group.Candidates.IsEmpty())
		{
			continue;
		}
		const FASTargetSnapshot& Target = Group.Snapshot;
		FTargetRing& Ring = Rings.FindOrAdd(Pair.Key);
		if (RefreshRing(Target, Group.Radius, Group.Height, Group.AttackReach, Now, Ring))
		{
			for (const int32 Index : Group.Candidates)
			{
				Leases.Remove(Agents[Index].Entity);
				Retries.Remove(Agents[Index].Entity);
			}
		}
		for (FSlot& Slot : Ring.Slots)
		{
			Slot.Occupant = FMassEntityHandle();
		}
		Group.Candidates.Sort([&](const int32 Left, const int32 Right)
		{
			const double LeftDistance = FVector::DistSquared2D(Agents[Left].Location, Target.Location);
			const double RightDistance = FVector::DistSquared2D(Agents[Right].Location, Target.Location);
			return LeftDistance == RightDistance ? Agents[Left].Entity.Index < Agents[Right].Entity.Index
				: LeftDistance < RightDistance;
		});

		const auto Occupy = [&](const FASMassMonsterEngagementAgent& Agent, const FLease& Lease)
		{
			FSlot& Slot = Ring.Slots[Lease.SlotIndex];
			Slot.Occupant = Agent.Entity;
			Slot.OccupantRadius = Agent.Radius;
			const bool bAtSlot = FVector::DistSquared2D(Agent.Location, Slot.Location)
				<= FMath::Square(ArrivalDistance(Agent))
				&& FMath::Abs(Agent.Location.Z - Slot.Location.Z) <= MaxGroundHeightDelta;
			Goals.Add(Agent.Entity, FASMassMonsterEngagementGoal{Target.Handle, Slot.Location, Lease.SlotIndex, bAtSlot});
		};

		// Keep working reservations before assigning free positions to the closest arrivals.
		for (const int32 Index : Group.Candidates)
		{
			const FASMassMonsterEngagementAgent& Agent = Agents[Index];
			FLease* Lease = Leases.Find(Agent.Entity);
			if (!Lease)
			{
				continue;
			}
			if (!Ring.Slots.IsValidIndex(Lease->SlotIndex) || !CanReserve(Ring, Lease->SlotIndex, Agent, Target, false))
			{
				Leases.Remove(Agent.Entity);
				continue;
			}
			const float Distance = FVector::Dist2D(Agent.Location, Ring.Slots[Lease->SlotIndex].Location);
			if (Agent.bControlled)
			{
				if (Lease->ControlStartedAt < 0.0)
				{
					Lease->ControlStartedAt = Now;
				}
			}
			else
			{
				Lease->ControlStartedAt = -1.0;
				if (Agent.bAttackMovementLocked || Distance <= ArrivalDistance(Agent)
					|| Distance <= Lease->BestDistance - 12.0f)
				{
					Lease->BestDistance = Distance;
					Lease->ExpiresAt = Now + ApproachLease;
				}
			}
			if (Now >= Lease->ExpiresAt || (Lease->ControlStartedAt >= 0.0
				&& Now - Lease->ControlStartedAt >= MaxControlHold))
			{
				ReportPathFailure(Agent.Entity, Target.Handle, Now);
				continue;
			}
			Occupy(Agent, *Lease);
		}

		for (const int32 Index : Group.Candidates)
		{
			const FASMassMonsterEngagementAgent& Agent = Agents[Index];
			if (Goals.Contains(Agent.Entity))
			{
				continue;
			}
			int32 BestIndex = INDEX_NONE;
			float BestDistance = TNumericLimits<float>::Max();
			const FRetry* Retry = Retries.Find(Agent.Entity);
			if (!Agent.bControlled && !Agent.bAttackMovementLocked && (!Retry || Now >= Retry->RetryAt))
			{
				for (int32 SlotIndex = 0; SlotIndex < Ring.Slots.Num(); ++SlotIndex)
				{
					if (Retry && SlotIndex == Retry->SlotIndex)
					{
						continue;
					}
					const float Distance = FVector::DistSquared2D(Agent.Location, Ring.Slots[SlotIndex].Location);
					if (Distance < BestDistance && CanReserve(Ring, SlotIndex, Agent, Target, true))
					{
						BestDistance = Distance;
						BestIndex = SlotIndex;
					}
				}
			}
			if (BestIndex != INDEX_NONE)
			{
				FLease& Lease = Leases.Add(Agent.Entity,
					FLease{Target.Handle, BestIndex, Now + ApproachLease, -1.0, FMath::Sqrt(BestDistance)});
				Occupy(Agent, Lease);
				continue;
			}

			FVector Direction = (Agent.Location - Target.Location).GetSafeNormal2D();
			if (Direction.IsNearlyZero())
			{
				const double Angle = UE_TWO_PI * (GetTypeHash(Agent.Entity) % 360u) / 360.0;
				Direction = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
			}
			const float PressureRadius = Ring.Radius + Group.Radius + Agent.Radius + BodySpacing;
			Goals.Add(Agent.Entity,
				FASMassMonsterEngagementGoal{Target.Handle, GetGroundReference(Target) + Direction * PressureRadius});
		}
	}
}

const FASMassMonsterEngagementGoal* UASMassMonsterEngagementSubsystem::FindGoal(
	const FMassEntityHandle Entity, const FASTargetHandle Target) const
{
	const FASMassMonsterEngagementGoal* Goal = Goals.Find(Entity);
	return Goal && Goal->Target == Target ? Goal : nullptr;
}

bool UASMassMonsterEngagementSubsystem::IsAttackPathClear(const FMassEntityHandle Entity,
	const FVector& Origin, const FASTargetSnapshot& Target) const
{
	const FVector Ground = GetGroundReference(Target);
	UWorld& World = *GetWorld();
	CSV_CUSTOM_STAT(MassMonsterMelee, Checks, 1, ECsvCustomStatOp::Accumulate);
	if (FMath::Abs(Origin.Z - Ground.Z) > MaxGroundHeightDelta)
	{
		const bool bSlopeReach = CVarMeleeSlopeReach.GetValueOnAnyThread() != 0 && IsConnectedSlope(World, Origin, Ground);
		CSV_CUSTOM_STAT(MassMonsterMelee, HeightOver60, 1, ECsvCustomStatOp::Accumulate);
		CSV_CUSTOM_STAT(MassMonsterMelee, SlopeReach, bSlopeReach ? 1 : 0, ECsvCustomStatOp::Accumulate);
		if (!bSlopeReach)
		{
			return false;
		}
	}
	if (!HasClearWorldPath(World, Origin, Target))
	{
		return false;
	}
	const FVector Surface = Ground + (Origin - Ground).GetSafeNormal2D() * Target.HitRadius;
	for (const FASMassMonsterEngagementAgent& Body : Bodies)
	{
		if (Body.Entity != Entity && ASMassMonsterEngagement::BlocksAttack(Origin, Surface, Body.Location, Body.Radius))
		{
			return false;
		}
	}
	return true;
}

void UASMassMonsterEngagementSubsystem::ReportPathFailure(const FMassEntityHandle Entity,
	const FASTargetHandle Target, const double Now)
{
	if (const FLease* Lease = Leases.Find(Entity); Lease && Lease->Target == Target)
	{
		Retries.Add(Entity, FRetry{Target, Lease->SlotIndex, Now + RetryDelay, Now + FailedSlotAvoidance});
		Leases.Remove(Entity);
		Goals.Remove(Entity);
	}
}
