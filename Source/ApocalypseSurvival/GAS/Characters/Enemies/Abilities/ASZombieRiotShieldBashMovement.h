#pragma once

#include "Math/Vector.h"

class AASZombieRiotCharacter;

namespace ASZombieRiotShieldBashMovement
{
	FVector FindDashEndpoint(const AASZombieRiotCharacter& Monster, const FVector& Direction, double Distance);

	/** Returns true when an obstruction stops the dash before the full step. */
	bool StepDash(AASZombieRiotCharacter& Monster, const FVector& Direction, double Distance);
}
