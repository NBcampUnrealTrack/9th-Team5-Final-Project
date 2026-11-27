#pragma once

#include "CoreMinimal.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "ASMassCrowdFieldSubsystem.generated.h"

class ANavigationData;
struct FASCrowdFrameStats;
struct FASCrowdNavTile;
struct FASCrowdObstacle;
struct FASCrowdFieldRuntime;

struct FASCrowdFieldWindow
{
	FIntPoint OriginCell = FIntPoint::ZeroValue;
	int32 Size = 0;

	bool operator==(const FASCrowdFieldWindow& Other) const = default;
};

struct FASCrowdField
{
	FASTargetHandle Target;
	FASCrowdFieldWindow Window;
	TBitArray<> Walkable;
	TArray<float> TimeToGoal;
	TArray<FVector2f> Direction;
	TMap<FIntPoint, uint32> TileVersionsUsed;
	double BuiltAtSeconds = 0.0;
};

struct FASCrowdAgentSample
{
	FVector2D Position = FVector2D::ZeroVector;
	float Radius = 0.0f;
	FASTargetHandle ChaseTarget;
};

UCLASS()
class APOCALYPSESURVIVAL_API UASMassCrowdFieldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void Update(TConstArrayView<FASCrowdAgentSample> Agents, float DeltaTime, FASCrowdFrameStats& Stats,
		bool bUpdateObstacleSnapshot = true);
	TSharedPtr<const FASCrowdField> FindField(FASTargetHandle Target) const;
	TOptional<FASCrowdFieldWindow> FindFieldWindow(FASTargetHandle Target) const;
	/** Returns the live density for this window. The view is valid only until the next Update. */
	TConstArrayView<float> FindDensity(FASTargetHandle Target, const FASCrowdFieldWindow& Window) const;
	FASTargetHandle FindBlockingObstacle(const FVector2D& Probe, float AgentRadiusWithPadding,
		bool bUseBodyDistance = false) const;
	/** The returned shape is valid only until the next Update. */
	const FASCrowdNavTile* FindCachedTile(FIntPoint Tile) const;

	/** Movement uses the current static tiles and obstacle snapshot. A direction field can be older. */
	TConstArrayView<FASCrowdObstacle> GetSolverObstacles() const;
	const FASCrowdField* FindSolverFieldAt(FASTargetHandle PreferredTarget, FVector2D Position) const;
	bool IsSolverCellWalkable(FVector2D Position) const;
	TOptional<float> SampleSolverTimeToGoal(FASTargetHandle Target, FVector2D Position) const;

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend struct FASMassCrowdFlowArrivalTestProbe;
	void SetFlowArrivalTestState(TSharedPtr<const FASCrowdField> Field, FASTargetHandle ObstacleHandle,
		const FASCrowdObstacle* Obstacle);
#endif

	UFUNCTION()
	void OnNavigationGenerated(ANavigationData* NavData);

	TSharedPtr<FASCrowdFieldRuntime> Runtime;
};
