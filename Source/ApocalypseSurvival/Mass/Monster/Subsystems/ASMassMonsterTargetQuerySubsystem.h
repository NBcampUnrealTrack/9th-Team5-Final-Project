#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "Mass/Monster/Combat/ASMassMonsterBodyCollision.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassMonsterTargetQuerySubsystem.generated.h"

class UMassEntitySubsystem;
class UDataAsset;
struct FASMassMonsterProneTraversalConfigFragment;

/**
 * 일반 공격과 공격 이동이 사용할 Mass 몬스터의 읽기 전용 타겟 조회 계층.
 *
 * 서버에서는 권한 있는 UASMassMonsterSubsystem의 관리 Entity를 조회하고,
 * 클라이언트에서는 Mass Client Bubble이 만든 복제 Entity를 조회한다.
 * 반환하는 TargetId는 현재 World 안에서만 유효한 FMassEntityHandle 번호이며,
 * RPC 또는 복제 데이터로 전송하면 안 된다.
 */
UCLASS()
class APOCALYPSESURVIVAL_API UASMassMonsterTargetQuerySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	struct FBodySnapshotEntry
	{
		ASMassMonsterBodyCollision::FBody Body;
		bool bVisibleToLocalTeam = false;
		FVector3f SteeringVelocity = FVector3f::ZeroVector;
		float SteeringSeconds = 0.0f;
		FMassEntityHandle Entity;
	};

	struct FProneBody
	{
		FVector Base;
		FQuat Rotation;
		FVector2D FootprintMin;
		FVector2D FootprintMax;
		float Height = 0.0f;
		FMassEntityHandle Entity;
		double DownedStartTimeSeconds = 0.0;

		double DistanceToFootprint(const FVector& Position) const;
	};

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	void SetBodySnapshot(TArray<FBodySnapshotEntry>&& Bodies, TArray<FProneBody>&& Prone);

	/** Ground clearance for a mover's rendered mesh. Does not move its gameplay body. */
	float GetProneTraversalLift(const ASMassMonsterBodyCollision::FBody& Mover) const;

	/** Immediately publishes a free get-up area so the next request and player move see it. */
	bool TryReserveStandingSpace(FMassEntityHandle Entity, const ASMassMonsterBodyCollision::FBody& Standing,
		const FTransform& Transform, const FASMassMonsterProneTraversalConfigFragment* Profile, double DownedStartTimeSeconds);

	/** Finds the first living Mass body touched by ordinary player movement. */
	bool FindBodyContact(const ASMassMonsterBodyCollision::FBody& Mover, const FVector& Delta,
		double& InOutTime, FVector& OutNormal) const;

	/** Finds contact with living bodies currently revealed to the local team. */
	bool FindVisibleBodyContact(const ASMassMonsterBodyCollision::FBody& Mover, const FVector& Delta,
		double& InOutTime, FVector& OutNormal) const;
	/** Tests only the short turn into a steering waypoint against the visible bodies' motion. */
	bool HasVisibleBodyContactDuringTurn(const ASMassMonsterBodyCollision::FBody& Mover,
		TConstArrayView<FVector> Steps, double StepSeconds) const;

	/** Tests whether the movement probe contacts a living body that also overlaps the goal. */
	bool HasContactWithGoalOccupant(const ASMassMonsterBodyCollision::FBody& Mover, const FVector& Delta,
		const ASMassMonsterBodyCollision::FBody& Goal) const;

	/**
	 * SearchOrigin 반경 안의 살아 있는 몬스터 중 PreferredLocation에 가장 가까운 대상을 반환한다.
	 * 클라이언트에서는 Client Bubble이 복제한 Entity만 조회한다.
	 */
	bool FindBestAliveMonsterTarget(const FVector& SearchOrigin, float SearchRadius,
		const FVector& PreferredLocation, bool bRequireVisibleToLocalTeam,
		uint64& OutTargetId, FVector& OutLocation, float& OutHitRadius) const;

	/** 현재 World에서만 유효한 TargetId를 최신 위치와 생존 상태로 갱신한다. */
	bool GetAliveMonsterTarget(uint64 TargetId, bool bRequireVisibleToLocalTeam,
		FVector& OutLocation, float& OutHitRadius) const;

	void ForEachVisibleMonsterTypeInRange(const FVector& Origin, float Radius,
		TFunctionRef<void(const UDataAsset&)> Visitor) const;

	/** 현재 World의 로컬 Entity ID에서 서버·클라이언트 공통 Mass replication ID를 얻는다. */
	bool GetMassNetworkId(uint64 TargetId, uint32& OutMassNetworkId) const;

	/** 서버 전용. Mass replication ID를 살아 있는 권한 Entity로 해석한다. */
	bool GetAliveMonsterTargetByNetworkId(uint32 MassNetworkId, uint64& OutTargetId,
		FVector& OutLocation, float& OutHitRadius) const;

private:
	FIntPoint BodyCell(const FVector& Position) const;
	bool IsStandingBodyOccupied(const ASMassMonsterBodyCollision::FBody& Standing, FMassEntityHandle Entity) const;
	bool HasHigherProneBodyOverlap(const ASMassMonsterBodyCollision::FBody& Standing, FMassEntityHandle Entity,
		double DownedStartTimeSeconds) const;
	bool CanReadVisibleBodies(bool& bFilterByTeamVisibility) const;
	bool FindBestClientReplicaTarget(const FVector& SearchOrigin, float SearchRadius,
		const FVector& PreferredLocation, bool bRequireVisibleToLocalTeam,
		uint64& OutTargetId, FVector& OutLocation, float& OutHitRadius) const;

	bool GetAliveClientReplicaTarget(uint64 TargetId, bool bRequireVisibleToLocalTeam,
		FVector& OutLocation, float& OutHitRadius) const;

	UPROPERTY(Transient)
	TObjectPtr<UMassEntitySubsystem> EntitySubsystem;
	TArray<FBodySnapshotEntry> BodySnapshot;
	TArray<FProneBody> ProneBodies;
	TMultiMap<FIntPoint, int32> UprightBodyCells;
	TMultiMap<FIntPoint, int32> ProneBodyCells;
	float BodyCellSize = 0.0f;
	float MaxUprightRadius = 0.0f;
	double MaxProneReach = 0.0;
};
