#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"

void FASMassMonsterMeleeConfigFragment::Validate()
{
	WindupDuration = FMath::Max(0.0f, WindupDuration);
	DirectionLockTimeBeforeHit = FMath::Clamp(
		DirectionLockTimeBeforeHit, 0.0f, WindupDuration);
	TrackingRotationRateDegrees = FMath::Max(0.0f, TrackingRotationRateDegrees);
	HitAngleDegrees = FMath::Clamp(HitAngleDegrees, 1.0f, 360.0f);
	FallbackAttackRange = FMath::Max(0.0f, FallbackAttackRange);
	FallbackAttackPower = FMath::Max(0.0f, FallbackAttackPower);
	FallbackAttackCooldown = FMath::Max(0.01f, FallbackAttackCooldown);
}
