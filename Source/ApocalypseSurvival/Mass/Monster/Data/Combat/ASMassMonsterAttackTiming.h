#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "MassEntityTypes.h"
#include "Mass/Monster/Data/ASMassMonsterTypes.h"
#include "Mass/Monster/Targeting/ASMonsterTargetTypes.h"
#include "ASMassMonsterAttackTiming.generated.h"

/** 공격 Processor가 후보를 기록하고 서버 스케줄러가 소비하는 개체별 상태다. */
USTRUCT()
struct FASMassMonsterAttackTimingFragment : public FMassFragment
{
	GENERATED_BODY()

	FASTargetHandle Target;
	double FirstReadyAt = -1.0;
	double EligibleAt = -1.0;
	float WindupSeconds = 0.0f;
	bool bRequested = false;

	void Request(FMassEntityHandle Entity, FASTargetHandle AttackTarget, double Now, float InitialJitterSeconds,
		float Windup);
	void ClearRequest();
};

namespace ASMassMonsterAttackTiming
{
	struct FStartRequest
	{
		FMassEntityHandle Entity;
		double EligibleAt = 0.0;
		EASMassMonsterAttackState StartState = EASMassMonsterAttackState::Windup;
	};

	float GetCooldown(FMassEntityHandle Entity, uint8 AttackSequence, float BaseCooldown, float Variance);

	/** Sorts by wait time and returns how many of the oldest eligible requests can start this frame. */
	int32 GetStartCount(TArray<FStartRequest>& Eligible, double Now, float DeltaTime, int32 BaselineStartsPerFrame,
		double MaxDeferralSeconds);
}
