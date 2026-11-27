#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "Mass/Monster/Data/ASMassMonsterTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"

class AASBarricadeActor;
class UWorld;
struct FASCrowdFrameStats;
struct FMassEntityManager;

enum class EASMassNavigationPurpose : uint8
{
	Chase,
	EngagementSlot,
	EngagementWait,
	BlockingTarget,
	ReturnHome,
	Count
};

enum class EASMassNavigationResult : uint8
{
	Full,
	Partial,
	Failed,
	Count
};

enum class EASMassBarricadeTargetEvent : uint8
{
	PrimarySelected,
	FlowArrivalSelected,
	FlowContactSelected,
	FlowAttackStallReleased
};

struct FASMassNavigationGate
{
	FVector Center = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	double HalfWidth = 0.0;
	double HalfHeight = 0.0;
	double QueueDepth = 400.0;
	double QueuePlaneOffset = 0.0;
};

/** The three forward sections use the same handedness for both sides of a turn. */
struct FASMassNavigationCornerSample
{
	uint64 CornerId = 0;
	FASMassNavigationGate Entrance;
	FASMassNavigationGate Turn;
	FASMassNavigationGate Exit;
	double TurnSign = 0.0;
};

struct FASMassNavigationMovementSample
{
	FVector Start = FVector::ZeroVector;
	FVector Proposed = FVector::ZeroVector;
	FVector Location = FVector::ZeroVector;
	FVector DesiredVelocity = FVector::ZeroVector;
	FVector MoveTarget = FVector::ZeroVector;
	FVector RequestedGoal = FVector::ZeroVector;
	double Radius = 0.0;
	float StuckTimeSeconds = 0.0f;
	float PathRefreshTimeRemaining = 0.0f;
	EASMassMonsterState Behavior = EASMassMonsterState::Idle;
	bool bHasMovementStart = false;
	bool bSteeringFallingBehind = false;
	bool bCachedPathValid = false;
	bool bShortPathDone = false;
	bool bHasPrimaryTarget = false;
	bool bHasBlockingTarget = false;
	bool bHasRequestedGoal = false;
	bool bBodyContact = false;
	bool bStaticContact = false;
	bool bUsablePath = false;
	bool bWantsMove = false;
	bool bPressureWait = false;
	bool bHasSlot = false;
	bool bHoldingOrAttacking = false;
	bool bHit = false;
};

struct FASMassNavigationRunInfo
{
	FString Condition;
	FString Capture;
	FString EntityConfig;
	FString OutputDirectory;
	FString NavData;
	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	FVector PlayerStart = FVector::ZeroVector;
	int32 Repeat = 1;
	int32 ExpectedCount = 0;
	int32 SpawnBatchSize = 0;
	float PathRefreshInterval = 0.0f;
	float TargetMoveRepathDistance = 0.0f;
	float AgentRadius = 0.0f;
	float AgentHeight = 0.0f;
	float SpawnInterval = 0.0f;
	float FrameRateLimit = 0.0f;
	float TraceStartSeconds = 0.0f;
	float TraceDurationSeconds = 0.0f;
	float NavDataRadius = 0.0f;
	float NavDataHeight = 0.0f;
	float NavDataMaxSlope = 0.0f;
	float CornerWidth = 0.0f;
	float MinimumNavGateWidthCm = 0.0f;
	float MinDistanceToEngagement = 0.0f;
	float PlayerTravelDistance = 0.0f;
	float PlayerSpeed = 0.0f;
	float CameraFov = 0.0f;
	bool bFogDisabled = false;
	bool bDayNightTimerPaused = false;
	float ArenaYawDegrees = 0.0f;
	bool bArenaMirrored = false;
	TOptional<FVector> TurnCenter;
	TOptional<FVector> SecondTurnCenter;
	TArray<FVector> StationaryCorners;
	TArray<FASMassNavigationCornerSample> ObservedCorners;
};

/** Test actor owns a collector for its server world. Processors observe only while that collector is active. */
class FASMassMonsterNavigationBenchmark
{
public:
	FASMassMonsterNavigationBenchmark(UWorld& World, const FASMassNavigationRunInfo& Run,
		const FASMassNavigationGate& Entrance, const FASMassNavigationGate& Exit);
	~FASMassMonsterNavigationBenchmark();

	static FASMassMonsterNavigationBenchmark* Find(const UWorld* World);

	void RegisterSpawn(FMassEntityHandle Entity, const FVector& ActualLocation);
	void MarkSpawnComplete();
	void RecordPlayerLocation(const FVector& Location);
	bool Finish(double ObservationEndSeconds);
	void SetBarricadeAttackFixture(AASBarricadeActor* Barricade);
	void RecordBarricadeAttackStart(const FMassEntityManager& EntityManager, FMassEntityHandle Entity,
		const FASTargetSnapshot& Target, double StartTimeSeconds);
	void RecordBarricadeTargetEvent(FMassEntityHandle Entity, FASTargetHandle Target, EASMassBarricadeTargetEvent Event);

	void RecordNavigationSettings(int32 Budget, float CorridorWidth, float OffsetFromBoundaries, float ChaseBoundaryInsetScale);
	void RecordCrowdFrame(const FASCrowdFrameStats& Stats, float DeltaSeconds);
	void RecordCrowdFlowFrame(const FASCrowdFrameStats& Stats, float DeltaSeconds);
	void RecordCrowdSolverFrame(const FASCrowdFrameStats& Stats);
	void RecordPathCandidate(FMassEntityHandle Entity, FASTargetHandle Target, EASMassNavigationPurpose Purpose,
		bool bInvalidated, bool bGoalMoved, bool bUsablePath, bool bDeferred, int32 SlotIndex = INDEX_NONE);
	void RecordPathResult(FMassEntityHandle Entity, bool bFindPathCalled, EASMassNavigationResult Result,
		double FindPathMilliseconds);
	void RecordMovement(FMassEntityHandle Entity, const FASMassNavigationMovementSample& Sample);

private:
	struct FState;
	TUniquePtr<FState> State;
};
