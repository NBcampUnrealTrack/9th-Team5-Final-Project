#include "Mass/Monster/Data/Combat/ASMassMonsterRangedFragments.h"

#include "Mass/Monster/Data/ASMassMonsterFragments.h"

bool ASMassMonsterRanged::IsMovementLocked(const FASMassMonsterCombatFragment& Combat, const double CurrentTime)
{
	return Combat.AttackState == EASMassMonsterAttackState::Windup
		|| (Combat.AttackState == EASMassMonsterAttackState::Recovering && CurrentTime < Combat.PhaseEndTimeSeconds);
}
