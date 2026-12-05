#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "ASMassCrowdSettings.generated.h"

/** Mesh-space bounds measured from the VAT position atlas. */
USTRUCT()
struct FASMassVATTraversalBounds
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Prone Traversal", meta = (AllowedClasses = "/Script/AnimToTexture.AnimToTextureDataAsset"))
	FSoftObjectPath VATAsset;

	UPROPERTY(EditAnywhere, Category = "Prone Traversal")
	FVector ProneMin = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Prone Traversal")
	FVector ProneMax = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Prone Traversal")
	FVector GetUpMin = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Prone Traversal")
	FVector GetUpMax = FVector::ZeroVector;
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Mass Monster Crowd"))
class APOCALYPSESURVIVAL_API UASMassCrowdSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float CellSize = 50.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (ClampMin = "1"))
	int32 FieldWindowCells = 160;

	UPROPERTY(Config, EditAnywhere, Category = "Grid")
	bool bOverridePlaneZ = false;

	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (EditCondition = "bOverridePlaneZ", Units = "cm"))
	double PlaneZOverride = 0.0;

	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (ClampMin = "0.0", Units = "cm"))
	float PlaneToleranceCm = 60.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (ClampMin = "0.01", Units = "ms"))
	float TileBakeBudgetMs = 1.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Grid", meta = (ClampMin = "0.01", Units = "s"))
	float TileValidateIntervalSeconds = 1.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "3"))
	int32 MaxActiveFields = 6;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "1"))
	int32 NonPlayerFieldMinChasers = 20;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.0", Units = "cm"))
	float GoalRadiusCm = 150.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.0", Units = "cm"))
	float RecenterDistanceCm = 1000.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.01", Units = "s"))
	float RebuildIntervalSeconds = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.0", Units = "cm"))
	float TargetRebuildDistanceCm = 100.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.0", Units = "s"))
	float FieldIdleSeconds = 5.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Field", meta = (ClampMin = "0.01", Units = "s"))
	float DensitySmoothingSeconds = 0.30f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.0"))
	float FreeFlowDensity = 0.30f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.0"))
	float JamDensity = 0.80f;

	/** Minimum relative traversal speed used to calculate field costs. */
	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float MinSpeedFactor = 0.15f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.0", Units = "s"))
	float WallCostSeconds = 0.6f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.0", Units = "s"))
	float BarricadeCrossCostSeconds = 4.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "0.01", Units = "cm"))
	float WallClearanceCm = 120.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Cost", meta = (ClampMin = "1.0", Units = "cm/s"))
	float ReferenceSpeed = 300.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "cm"))
	float FlowEnterMarginCm = 400.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "cm"))
	float FlowExitMarginCm = 200.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "s"))
	float InvalidGraceSeconds = 0.5f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0"))
	float LateralGain = 0.6f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", ClampMax = "90.0", Units = "deg"))
	float MaxLateralAngleDeg = 35.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "cm"))
	float LookAheadCm = 200.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "cm"))
	float BarricadeProbeCm = 50.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Flow", meta = (ClampMin = "0.0", Units = "s"))
	float BlockingAttackStallSeconds = 3.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "1"))
	int32 SolverIterations = 3;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Softness = 0.10f;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "0.0", ClampMax = "0.5"))
	float FrontWeight = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float Relaxation = 0.8f;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "0.0", Units = "cm"))
	float PriorityTieCm = 5.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Solver", meta = (ClampMin = "0.0", Units = "cm"))
	float SolverLowLodDistanceCm = 5000.0f;

	UPROPERTY(Config, EditAnywhere, Category = "Prone Traversal")
	TArray<FASMassVATTraversalBounds> VATTraversalBounds;
};
