#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassElementStatusFragment.generated.h"

/** Mass 몬스터의 속성 상태이상 (서버). ASElementStatusLibrary에서만 읽고 쓴다. */
USTRUCT()
struct APOCALYPSESURVIVAL_API FASMassElementStatusFragment : public FMassFragment
{
	GENERATED_BODY()

	double BurnEndTimeSeconds = 0.0;
	double NextBurnTickTimeSeconds = 0.0;
	FASTargetHandle BurnInstigator;
	double FrozenEndTimeSeconds = 0.0;
	double MarkedEndTimeSeconds = 0.0;
	double WeakenedEndTimeSeconds = 0.0;
	double AmmoSlowEndTimeSeconds = 0.0;
	double NextAmmoStunTimeSeconds = 0.0;
	float AmmoSlowMultiplier = 1.0f;

	float GetMoveSpeedMultiplier(double CurrentTimeSeconds) const
	{
		return CurrentTimeSeconds < AmmoSlowEndTimeSeconds ? AmmoSlowMultiplier : 1.0f;
	}
};
