#include "Mass/Monster/Crowd/ASMassCrowdMove.h"

#include "Engine/World.h"
#include "MassNavigationFragments.h"
#include "Mass/Monster/Crowd/ASMassCrowdFieldSubsystem.h"
#include "Mass/Monster/Crowd/ASMassCrowdFragments.h"
#include "Mass/Monster/Crowd/ASMassCrowdGrid.h"
#include "Mass/Monster/Crowd/ASMassCrowdSettings.h"
#include "Mass/Monster/Data/ASMassMonsterFragments.h"
#include "Mass/Monster/Processors/ASMassMonsterActorSeparationProcessor.h"
#include "Mass/Monster/Subsystems/ASMonsterTargetSubsystem.h"
#include "ProfilingDebugging/CsvProfiler.h"

CSV_DEFINE_STAT_GLOBAL(ASMassCrowdFlowMove);

namespace
{
	constexpr float FlowContactToleranceCm = 10.0f;

	int32 CellIndex(FIntPoint Cell, int32 Size)
	{
		return Cell.X >= 0 && Cell.X < Size && Cell.Y >= 0 && Cell.Y < Size ? Cell.Y * Size + Cell.X : INDEX_NONE;
	}

	double DistanceFromWindowEdge(const FASCrowdFieldWindow& Window, const FVector2D& Position, float CellSize)
	{
		const FVector2D Relative = Position - FVector2D(Window.OriginCell.X, Window.OriginCell.Y) * CellSize;
		const double Span = static_cast<double>(Window.Size) * CellSize;
		return FMath::Min(FMath::Min(Relative.X, Relative.Y), Span - FMath::Max(Relative.X, Relative.Y));
	}

	bool IsInsideWindow(const FASCrowdFieldWindow& Window, const FVector2D& Position,
		const UASMassCrowdSettings& Settings, bool bWasActive)
	{
		const double EdgeDistance = DistanceFromWindowEdge(Window, Position, Settings.CellSize);
		return bWasActive ? EdgeDistance > Settings.FlowExitMarginCm : EdgeDistance >= Settings.FlowEnterMarginCm;
	}

	bool SampleField(const FASCrowdField* Field, const FVector2D& Position, float CellSize,
		FVector2f& OutDirection, float& OutTime)
	{
		return Field && ASMassCrowdGrid::Sample(Field->Window.OriginCell, Field->Window.Size, CellSize, Field->Walkable,
			Field->TimeToGoal, Field->Direction, Position, OutDirection, OutTime);
	}

	FVector2D MakeBlockingProbe(const FVector2D& Position, const FVector2D& Direction, float AgentRadius,
		const UASMassCrowdSettings& Settings)
	{
		return Position + Direction * (AgentRadius + Settings.BarricadeProbeCm);
	}

	float AgentRadiusWithPadding(float AgentRadius)
	{
		return AgentRadius + GetDefault<UASMassMonsterActorSeparationProcessor>()->GetSeparationPadding();
	}

	FVector2D DensityGradient(const FASCrowdField& Field, TConstArrayView<float> Density, FIntPoint Cell, float CellSize)
	{
		const int32 CenterIndex = CellIndex(Cell, Field.Window.Size);
		if (!Density.IsValidIndex(CenterIndex))
		{
			return FVector2D::ZeroVector;
		}

		const auto IsLinked = [&](int32 Index)
		{
			return Density.IsValidIndex(Index) && Field.Walkable[Index];
		};
		const auto Derivative = [&](FIntPoint Step)
		{
			const int32 Plus = CellIndex(Cell + Step, Field.Window.Size);
			const int32 Minus = CellIndex(Cell - Step, Field.Window.Size);
			const bool bHasPlus = IsLinked(Plus);
			const bool bHasMinus = IsLinked(Minus);
			const float PlusDensity = Density[bHasPlus ? Plus : CenterIndex];
			const float MinusDensity = Density[bHasMinus ? Minus : CenterIndex];
			const double Span = bHasPlus && bHasMinus ? 2.0 * CellSize : CellSize;
			return (PlusDensity - MinusDensity) / Span;
		};
		return FVector2D(Derivative(FIntPoint(1, 0)), Derivative(FIntPoint(0, 1)));
	}

	FVector2D ApplyLateralSteering(const FVector2D& Direction, const FVector2D& Gradient, const UASMassCrowdSettings& Settings)
	{
		const FVector2D Lateral = (Direction * FVector2D::DotProduct(Gradient, Direction) - Gradient).GetClampedToMaxSize(1.0);
		const FVector2D Steering = (Direction + Lateral * Settings.LateralGain).GetSafeNormal();
		const double MaxAngle = FMath::DegreesToRadians(static_cast<double>(Settings.MaxLateralAngleDeg));
		const double MinDot = FMath::Cos(MaxAngle);
		return FVector2D::DotProduct(Steering, Direction) < MinDot
			? Direction * MinDot + Lateral.GetSafeNormal() * FMath::Sin(MaxAngle)
			: Steering;
	}

	bool SetFlowBlockingTarget(FASTargetHandle Blocking, FASMassMonsterTargetFragment& Target, const UWorld& World)
	{
		if (!Blocking.IsValid() || !Target.HasPrimaryTarget() || Target.HasBlockingTarget())
		{
			return false;
		}

		const UASMonsterTargetSubsystem* Targets = World.GetSubsystem<UASMonsterTargetSubsystem>();
		FASTargetSnapshot Snapshot;
		if (!Targets || !Targets->ResolveTarget(Blocking, Snapshot) || !Snapshot.bAlive || !Snapshot.bAttackable
			|| !Snapshot.Actor.IsValid()
			|| !ASHasAllTargetCapabilities(Snapshot.Capabilities, EASMonsterTargetCapability::BlockingTarget))
		{
			return false;
		}

		Target.BlockingTarget = Blocking;
		Target.CachedBlockingTargetLocation = Snapshot.Location;
		Target.FlowBlockingTargetSelectedAt = World.GetTimeSeconds();
		return true;
	}
}

void ASMassCrowd::ResetFlow(FASMassMonsterCrowdFragment& Crowd)
{
	Crowd = FASMassMonsterCrowdFragment();
}

bool ASMassCrowd::IsInsideFlowWindow(const UASMassCrowdFieldSubsystem& FieldSubsystem, const FVector& EntityLocation,
	FASTargetHandle Target, bool bWasActive)
{
	const UASMassCrowdSettings& Settings = *GetDefault<UASMassCrowdSettings>();
	const FVector2D Position(EntityLocation.X, EntityLocation.Y);
	const TSharedPtr<const FASCrowdField> Published = FieldSubsystem.FindField(Target);
	if (Published && IsInsideWindow(Published->Window, Position, Settings, bWasActive))
	{
		return true;
	}
	const TOptional<FASCrowdFieldWindow> Pending = FieldSubsystem.FindFieldWindow(Target);
	return Pending ? IsInsideWindow(*Pending, Position, Settings, bWasActive) : bWasActive && !Published;
}

bool ASMassCrowd::TrySelectFlowContactBlocker(const UASMassCrowdFieldSubsystem& FieldSubsystem,
	const FVector& EntityLocation, float AgentRadius, FASMassMonsterTargetFragment& Target, const UWorld& World)
{
	const FASTargetHandle Blocking = FieldSubsystem.FindBlockingObstacle(FVector2D(EntityLocation.X, EntityLocation.Y),
		AgentRadiusWithPadding(AgentRadius) + FlowContactToleranceCm, true);
	return SetFlowBlockingTarget(Blocking, Target, World);
}

bool ASMassCrowd::ReleaseStalledBlockingTarget(FASMassMonsterTargetFragment& Target, const double CurrentTime,
	const double StallSeconds)
{
	if (!Target.HasFlowBlockingTarget() || Target.bStartedFlowBlockingAttack
		|| CurrentTime < Target.FlowBlockingTargetSelectedAt + StallSeconds)
	{
		return false;
	}

	Target.ClearBlockingTarget();
	return true;
}

ASMassCrowd::EFlowResult ASMassCrowd::TryApplyFlowMove(const UASMassCrowdFieldSubsystem& FieldSubsystem,
	const FVector& EntityLocation, float DeltaTime, float ChaseSpeed, float AgentRadius, bool bEligible,
	FASTargetHandle ActiveTarget, FASMassMonsterTargetFragment& Target, FASMassMonsterCrowdFragment& Crowd,
	FMassMoveTargetFragment& MoveTarget, UWorld& World)
{
	CSV_SCOPED_TIMING_STAT_GLOBAL(ASMassCrowdFlowMove);

	const bool bWasActive = Crowd.bFlowActive;
	const auto ExitCurrentFlow = [&]()
	{
		ResetFlow(Crowd);
		return bWasActive ? EFlowResult::Exited : EFlowResult::Inactive;
	};
	if (!bEligible || !ActiveTarget.IsValid() || (bWasActive && Crowd.FieldTarget != ActiveTarget))
	{
		return ExitCurrentFlow();
	}

	const UASMassCrowdSettings& Settings = *GetDefault<UASMassCrowdSettings>();
	const float CellSize = Settings.CellSize;
	const FVector2D Position(EntityLocation.X, EntityLocation.Y);
	const TSharedPtr<const FASCrowdField> Field = FieldSubsystem.FindField(ActiveTarget);
	if (Field && !IsInsideWindow(Field->Window, Position, Settings, bWasActive))
	{
		return ExitCurrentFlow();
	}

	FVector2f SampledDirection;
	float SampledTime;
	Crowd.SqueezeRemainingSeconds = FMath::Max(0.0f, Crowd.SqueezeRemainingSeconds - DeltaTime);
	if (!SampleField(Field.Get(), Position, CellSize, SampledDirection, SampledTime))
	{
		if (bWasActive)
		{
			Crowd.InvalidSampleSeconds += DeltaTime;
			if (Crowd.InvalidSampleSeconds <= Settings.InvalidGraceSeconds)
			{
				// Keep the last valid move command while the Field is unavailable.
				return EFlowResult::Active;
			}
		}
		return ExitCurrentFlow();
	}

	const FVector2D Direction(SampledDirection.X, SampledDirection.Y);
	const FVector2D Probe = MakeBlockingProbe(Position, Direction, AgentRadius, Settings);
	const FASTargetHandle Blocking = FieldSubsystem.FindBlockingObstacle(Probe, AgentRadiusWithPadding(AgentRadius));
	if (SetFlowBlockingTarget(Blocking, Target, World))
	{
		ResetFlow(Crowd);
		return EFlowResult::Exited;
	}

	const TConstArrayView<float> Density = FieldSubsystem.FindDensity(ActiveTarget, Field->Window);
	const FIntPoint Cell = ASMassCrowdGrid::WorldToCell(Position, CellSize) - Field->Window.OriginCell;
	const FVector2D Steering = ApplyLateralSteering(Direction, DensityGradient(*Field, Density, Cell, CellSize), Settings);

	if (MoveTarget.GetCurrentAction() != EMassMovementAction::Move)
	{
		MoveTarget.CreateNewAction(EMassMovementAction::Move, World);
	}
	MoveTarget.Forward = FVector(Steering.X, Steering.Y, 0.0);
	MoveTarget.Center = EntityLocation;
	MoveTarget.DesiredSpeed.Set(ChaseSpeed);
	MoveTarget.DistanceToGoal = Settings.LookAheadCm;
	MoveTarget.EntityDistanceToGoal = FMassMoveTargetFragment::UnsetDistance;
	MoveTarget.IntentAtGoal = EMassMovementAction::Move;

	Crowd.bFlowActive = true;
	Crowd.FieldTarget = ActiveTarget;
	Crowd.FlowDirection = SampledDirection;
	Crowd.InvalidSampleSeconds = 0.0f;
	if (!bWasActive || FVector2D::DotProduct(Position - Crowd.ProgressAnchor, Direction) >= 20.0)
	{
		Crowd.ProgressAnchor = Position;
		Crowd.ProgressSeconds = 0.0f;
	}
	else
	{
		Crowd.ProgressSeconds += DeltaTime;
		const int32 Index = CellIndex(Cell, Field->Window.Size);
		if (Crowd.ProgressSeconds >= 2.0f && Density.IsValidIndex(Index) && Density[Index] >= 0.5f)
		{
			Crowd.SqueezeRemainingSeconds = 1.0f;
			Crowd.ProgressSeconds = 0.0f;
		}
	}

	return bWasActive ? EFlowResult::Active : EFlowResult::Entered;
}
