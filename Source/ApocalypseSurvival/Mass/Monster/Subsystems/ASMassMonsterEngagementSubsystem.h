#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassMonsterEngagementSubsystem.generated.h"

class UASMonsterTargetSubsystem;

struct FASMassMonsterEngagementAgent
{
	FMassEntityHandle Entity;
	FVector Location = FVector::ZeroVector;
	FASTargetHandle Target;
	float Radius = 0.0f;
	float Height = 0.0f;
	float AttackReach = 0.0f;
	bool bControlled = false;
	bool bAttackMovementLocked = false;
};

struct FASMassMonsterEngagementGoal
{
	FASTargetHandle Target;
	FVector Location = FVector::ZeroVector;
	int32 SlotIndex = INDEX_NONE;
	bool bAtSlot = false;

	bool HasSlot() const { return SlotIndex != INDEX_NONE; }
};

/** Authority-only melee reservations. The occupants are Mass entities and never depend on representation. */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterEngagementSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	void Update(const UASMonsterTargetSubsystem& Targets, TConstArrayView<FASMassMonsterEngagementAgent> Agents,
		double Now);
	const FASMassMonsterEngagementGoal* FindGoal(FMassEntityHandle Entity, FASTargetHandle Target) const;
	bool IsAttackPathClear(FMassEntityHandle Entity, const FVector& Origin, const FASTargetSnapshot& Target) const;
	void ReportPathFailure(FMassEntityHandle Entity, FASTargetHandle Target, double Now);

private:
	struct FSlot
	{
		FVector Location = FVector::ZeroVector;
		FMassEntityHandle Occupant;
		float OccupantRadius = 0.0f;
		bool bValid = false;
	};

	struct FTargetRing
	{
		TArray<FSlot> Slots;
		float Radius = 0.0f;
		float AgentRadius = 0.0f;
		float AgentHeight = 0.0f;
		double NextProjectionTime = 0.0;
	};

	struct FLease
	{
		FASTargetHandle Target;
		int32 SlotIndex = INDEX_NONE;
		double ExpiresAt = 0.0;
		double ControlStartedAt = -1.0;
		float BestDistance = 0.0f;
	};

	struct FRetry
	{
		FASTargetHandle Target;
		int32 SlotIndex = INDEX_NONE;
		double RetryAt = 0.0;
		double AvoidUntil = 0.0;
	};

	bool RefreshRing(const FASTargetSnapshot& Target, float AgentRadius, float AgentHeight, float AttackReach, double Now,
		FTargetRing& Ring) const;
	bool CanReserve(const FTargetRing& Ring, int32 SlotIndex, const FASMassMonsterEngagementAgent& Agent,
		const FASTargetSnapshot& Target, bool bNewReservation) const;

	TMap<FASTargetHandle, FTargetRing> Rings;
	TMap<FMassEntityHandle, FLease> Leases;
	TMap<FMassEntityHandle, FRetry> Retries;
	TMap<FMassEntityHandle, FASMassMonsterEngagementGoal> Goals;
	TArray<FASMassMonsterEngagementAgent> Bodies;
};

namespace ASMassMonsterEngagement
{
	int32 CalculateSlotCount(float RingRadius, float RequiredSpacing);
	bool BlocksAttack(const FVector& Origin, const FVector& End, const FVector& Body, float BodyRadius);
}
