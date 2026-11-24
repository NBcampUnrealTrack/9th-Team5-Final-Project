#include "Mass/Monster/Data/Combat/ASMassMonsterAttackTiming.h"

#include "Math/RandomStream.h"

void FASMassMonsterAttackTimingFragment::Request(const FMassEntityHandle Entity, const FASTargetHandle AttackTarget,
	const double Now, const float InitialJitterSeconds, const float Windup)
{
	if (FirstReadyAt < 0.0)
	{
		FRandomStream Random(static_cast<int32>(GetTypeHash(Entity)));
		FirstReadyAt = Now + Random.GetFraction() * InitialJitterSeconds;
	}
	if (AttackTarget != Target)
	{
		Target = AttackTarget;
		EligibleAt = FMath::Max(Now, FirstReadyAt);
	}
	WindupSeconds = Windup;
	bRequested = true;
}

void FASMassMonsterAttackTimingFragment::ClearRequest()
{
	Target = FASTargetHandle();
	EligibleAt = -1.0;
	bRequested = false;
}

float ASMassMonsterAttackTiming::GetCooldown(const FMassEntityHandle Entity, const uint8 AttackSequence,
	const float BaseCooldown, const float Variance)
{
	FRandomStream Random(static_cast<int32>(HashCombineFast(GetTypeHash(Entity), GetTypeHash(AttackSequence))));
	return FMath::Max(0.01f, BaseCooldown * (1.0f + Random.FRandRange(-Variance, Variance)));
}

int32 ASMassMonsterAttackTiming::GetStartCount(TArray<FStartRequest>& Eligible, const double Now,
	const float DeltaTime, const int32 BaselineStartsPerFrame, const double MaxDeferralSeconds)
{
	if (Eligible.Num() <= BaselineStartsPerFrame)
	{
		return Eligible.Num();
	}

	Eligible.Sort([](const FStartRequest& A, const FStartRequest& B)
	{
		return A.EligibleAt == B.EligibleAt ? A.Entity.Index < B.Entity.Index : A.EligibleAt < B.EligibleAt;
	});

	int32 Starts = BaselineStartsPerFrame;
	const double FrameSeconds = FMath::Max(static_cast<double>(DeltaTime), 1.0 / 120.0);
	for (int32 Index = Starts; Index < Eligible.Num(); ++Index)
	{
		// The prefix shares this deadline or an earlier one. Increase throughput on bursts or hitches
		// so no valid request waits behind a fixed per-frame cap for longer than the scheduling window.
		const double TimeLeft = FMath::Max(0.0, Eligible[Index].EligibleAt + MaxDeferralSeconds - Now);
		const int32 FramesLeft = FMath::FloorToInt(TimeLeft / FrameSeconds) + 1;
		Starts = FMath::Max(Starts, FMath::DivideAndRoundUp(Index + 1, FramesLeft));
	}
	return Starts;
}
