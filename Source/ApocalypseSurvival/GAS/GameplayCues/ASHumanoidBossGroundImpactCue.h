#pragma once

#include "CoreMinimal.h"
#include "GameplayCueNotify_Static.h"
#include "ASHumanoidBossGroundImpactCue.generated.h"

class UNiagaraSystem;
class UParticleSystem;

/** One-shot ground impact effect (debris, rock burst, dust) played at the cue location. Scales with the cue's RawMagnitude. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASHumanoidBossGroundImpactCue : public UGameplayCueNotify_Static
{
	GENERATED_BODY()

public:
	virtual bool OnExecute_Implementation(AActor* MyTarget, const FGameplayCueParameters& Parameters) const override;

protected:
	/** Spawns one copy, applying the per-copy piece counts before it starts. */
	void SpawnCopy(UWorld* World, const FVector& Location, const FRotator& Rotation, float Scale, FRandomStream& Random, float TimeDilation = 1.0f) const;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Niagara system spawned at the impact location."))
	TObjectPtr<UNiagaraSystem> ImpactSystem;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Cascade particle system spawned at the impact location. When set it is played instead of the Niagara system. Scale, spread and ground snapping apply the same way."))
	TObjectPtr<UParticleSystem> CascadeSystem;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Streak", meta = (ToolTip = "Turn the effect to face the cue direction (the cue's Normal). For effects that travel along a path, such as the charge dust streak."))
	bool bOrientToDirection = false;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Streak", meta = (EditCondition = "bOrientToDirection", Units = "deg", ToolTip = "Yaw added to the cue direction, to line up the direction the effect travels with the cue direction. An effect that travels along its local +Y needs -90."))
	float DirectionYawOffset = 0.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Streak", meta = (ClampMin = "0.0", Units = "s", ToolTip = "Time the effect takes to travel along its path at normal speed. When the cue's NormalizedMagnitude carries the travel time in seconds, playback speed is scaled so the effect finishes its path in that time. 0 keeps normal speed."))
	float PathDuration = 0.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "1.0", Units = "cm", ToolTip = "Attack radius at which the effect plays at scale 1. Larger radii scale the effect up."))
	float ReferenceRadius = 300.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.01", ToolTip = "Smallest scale applied from the cue magnitude."))
	float MinScale = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.01", ToolTip = "Largest scale applied from the cue magnitude."))
	float MaxScale = 3.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "1", ClampMax = "64", ToolTip = "How many copies are spawned. 1 plays one effect at the impact center. More than 1 spreads copies across the attack area."))
	int32 SpawnCount = 1;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Fraction of the attack radius that copies are scattered over when Spawn Count is above 1."))
	float SpreadRadiusFraction = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.0", ClampMax = "1.0", ToolTip = "Random shift of each copy as a fraction of the gap between copies. 0 is a perfectly regular pattern."))
	float SpreadJitter = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ClampMin = "0.01", ToolTip = "Scale of each copy when Spawn Count is above 1. The cue magnitude then only sets the spread area."))
	float SpreadInstanceScale = 0.8f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (ToolTip = "Trace down from the cue location and play the effect on the floor it finds. The cue location is often the boss body height, not the floor."))
	bool bSnapToGround = true;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (EditCondition = "bSnapToGround", ClampMin = "0.0", Units = "cm", ToolTip = "How far above the cue location the floor trace starts."))
	float GroundTraceUp = 100.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (EditCondition = "bSnapToGround", ClampMin = "0.0", Units = "cm", ToolTip = "How far below the cue location the floor trace searches."))
	float GroundTraceDown = 1200.0f;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ClampMin = "0", ClampMax = "64", ToolTip = "Fewest rocks each copy throws. 0 for both Min and Max keeps the system's own amount."))
	int32 MinPiecesPerCopy = 0;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ClampMin = "0", ClampMax = "64", ToolTip = "Most rocks each copy throws. Each copy picks a random amount between Min and Max."))
	int32 MaxPiecesPerCopy = 0;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ToolTip = "Niagara user parameter that receives the rock count (the system's grid X count; Y and Z are set to 1)."))
	FName PieceCountParameter = TEXT("Spawn Grid X Count");

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ClampMin = "-1", ToolTip = "Overrides the system's dust puff count. -1 keeps the system's own amount."))
	int32 PuffCount = -1;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ClampMin = "-1", ToolTip = "Overrides the system's spark count. -1 keeps the system's own amount."))
	int32 SparkCount = -1;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX|Pieces", meta = (ClampMin = "-1", ToolTip = "Overrides the system's light flash count. -1 keeps the system's own amount."))
	int32 LightCount = -1;

	UPROPERTY(EditDefaultsOnly, Category = "AS|HumanoidBoss|VFX", meta = (Units = "cm", ToolTip = "Vertical offset added to the cue location, to lift the effect off the floor if needed."))
	float ZOffset = 0.0f;
};
