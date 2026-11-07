#include "MapSystem/Spawn/ASSpawnTypes.h"

#include "Math/RandomStream.h"

FASZoneSpawnSettings::FASZoneSpawnSettings()
{
	Home.LeashRadius = 2000.0f;
	Home.ReturnAcceptanceRadius = 100.0f;
	Home.DetectionRadius = 1000.0f;
	Home.LoseTargetRadius = 1400.0f;
	Home.ReturnHealthPercentPerSecond = 5.0f;
	Home.ReturnMoveSpeedMultiplier = 3.0f;
}

bool ASSpawnRules::IsDangerInRange(int32 Danger, int32 Min, int32 Max)
{
	return Danger >= Min && Danger <= Max;
}

int32 ASSpawnRules::PickWeightedIndex(TConstArrayView<float> Weights, FRandomStream& Random)
{
	double TotalWeight = 0.0;
	int32 LastPositiveIndex = INDEX_NONE;
	for (int32 Index = 0; Index < Weights.Num(); ++Index)
	{
		if (Weights[Index] > 0.0f)
		{
			TotalWeight += Weights[Index];
			LastPositiveIndex = Index;
		}
	}
	if (TotalWeight <= 0.0)
	{
		return INDEX_NONE;
	}

	double Remaining = Random.FRand() * TotalWeight;
	for (int32 Index = 0; Index < Weights.Num(); ++Index)
	{
		if (Weights[Index] > 0.0f)
		{
			Remaining -= Weights[Index];
			if (Remaining < 0.0)
			{
				return Index;
			}
		}
	}
	return LastPositiveIndex;
}

TArray<int32> ASSpawnRules::CollectNightCandidatePoints(TConstArrayView<FTransform> Points,
	TConstArrayView<FVector> Players, float Radius, TFunctionRef<bool(const FVector&)> IsSeen)
{
	TArray<int32> Candidates;
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		const FTransform& Point = Points[Index];
		for (const FVector& Player : Players)
		{
			if (FVector::DistSquared2D(Point.GetLocation(), Player) <= FMath::Square(Radius))
			{
				if (!IsSeen(Point.GetLocation()))
				{
					Candidates.Add(Index);
				}
				// 플레이어 원이 겹쳐도 같은 지점을 다시 추가하지 않는다.
				break;
			}
		}
	}
	return Candidates;
}

double ASSpawnRules::GetNightPointQuota(int32 Total, int32 PlayerCount,
	int32 CandidateCount, int32 ReleaseCount, float DangerMultiplier)
{
	if (Total <= 0 || PlayerCount <= 0 || CandidateCount <= 0 || ReleaseCount <= 0 ||
		!FMath::IsFinite(DangerMultiplier) || DangerMultiplier < 0.0f)
	{
		return 0.0;
	}
	return static_cast<double>(Total) * PlayerCount / CandidateCount / ReleaseCount * DangerMultiplier;
}
