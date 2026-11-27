#pragma once

#include "CoreMinimal.h"

class UASMassCrowdFieldSubsystem;
class UWorld;
struct FASMassMonsterCrowdFragment;
struct FASMassMonsterTargetFragment;
struct FASTargetHandle;
struct FMassMoveTargetFragment;

namespace ASMassCrowd
{
	enum class EFlowResult : uint8
	{
		Inactive,
		Entered,
		Active,
		Exited
	};

	void ResetFlow(FASMassMonsterCrowdFragment& Crowd);
	bool IsInsideFlowWindow(const UASMassCrowdFieldSubsystem& FieldSubsystem, const FVector& EntityLocation,
		FASTargetHandle Target, bool bWasActive);
	bool TrySelectFlowContactBlocker(const UASMassCrowdFieldSubsystem& FieldSubsystem, const FVector& EntityLocation,
		float AgentRadius, FASMassMonsterTargetFragment& Target, const UWorld& World);
	bool ReleaseStalledBlockingTarget(FASMassMonsterTargetFragment& Target, double CurrentTime, double StallSeconds);
	EFlowResult TryApplyFlowMove(const UASMassCrowdFieldSubsystem& FieldSubsystem, const FVector& EntityLocation,
		float DeltaTime, float ChaseSpeed, float AgentRadius, bool bEligible, FASTargetHandle ActiveTarget,
		FASMassMonsterTargetFragment& Target, FASMassMonsterCrowdFragment& Crowd, FMassMoveTargetFragment& MoveTarget, UWorld& World);
}
