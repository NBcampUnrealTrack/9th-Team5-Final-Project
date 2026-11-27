#pragma once

#include "CoreMinimal.h"

namespace ASMassMonsterBodyCollision
{
	struct FBody
	{
		FVector Base = FVector::ZeroVector;
		float Radius = 0.0f;
		float Height = 0.0f;
	};

	/** Clips horizontal movement at the first body contact. An existing overlap can be exited. */
	bool FindContact(const FBody& Mover, const FVector& Delta, const FBody& Blocker,
		double& InOutTime, FVector& OutNormal, bool bUseTangentRoundoffTolerance = true);
}
