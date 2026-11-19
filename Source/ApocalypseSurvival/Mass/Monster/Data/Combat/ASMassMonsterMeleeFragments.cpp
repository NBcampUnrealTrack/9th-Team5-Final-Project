#include "Mass/Monster/Data/Combat/ASMassMonsterMeleeFragments.h"

#include "Mass/Monster/Data/ASMassMonsterFragments.h"

void FASMassMonsterMeleeConfigFragment::Validate()
{
	WindupDuration = FMath::Max(0.0f, WindupDuration);
	DirectionLockTimeBeforeHit = FMath::Clamp(
		DirectionLockTimeBeforeHit, 0.0f, WindupDuration);
	RecoveryDuration = FMath::Max(0.0f, RecoveryDuration);
	TrackingRotationRateDegrees = FMath::Max(0.0f, TrackingRotationRateDegrees);
	HitAngleDegrees = FMath::Clamp(HitAngleDegrees, 1.0f, 360.0f);
	FallbackAttackRange = FMath::Max(0.0f, FallbackAttackRange);
	FallbackAttackPower = FMath::Max(0.0f, FallbackAttackPower);
	FallbackAttackCooldown = FMath::Max(0.01f, FallbackAttackCooldown);
}

bool ASMassMonsterMelee::IsMovementLocked(const FASMassMonsterCombatFragment& Combat, const double CurrentTime)
{
	return Combat.AttackState == EASMassMonsterAttackState::Windup
		|| Combat.AttackState == EASMassMonsterAttackState::Executing
		|| (Combat.AttackState == EASMassMonsterAttackState::Recovering && CurrentTime < Combat.PhaseEndTimeSeconds);
}

bool ASMassMonsterMelee::IsPointInsideAttackCone(
	const FVector& TargetLocation,
	const float TargetRadius,
	const FVector& Origin,
	const FVector& Direction,
	const float Range,
	const float FullAngleDegrees)
{
	const FVector Offset = TargetLocation - Origin;
	const float DistanceSquared = Offset.SizeSquared2D();
	const float EffectiveRange = FMath::Max(0.0f, Range) + FMath::Max(0.0f, TargetRadius);
	if (DistanceSquared > FMath::Square(EffectiveRange))
	{
		return false;
	}

	if (DistanceSquared <= KINDA_SMALL_NUMBER || FullAngleDegrees >= 360.0f - KINDA_SMALL_NUMBER)
	{
		return true;
	}

	const FVector SafeDirection = Direction.GetSafeNormal2D();
	if (SafeDirection.IsNearlyZero())
	{
		return false;
	}

	const float HalfAngleRadians = FMath::DegreesToRadians(
		FMath::Clamp(FullAngleDegrees, 1.0f, 360.0f) * 0.5f);
	return FVector::DotProduct(SafeDirection, Offset.GetSafeNormal2D()) >= FMath::Cos(HalfAngleRadians);
}
