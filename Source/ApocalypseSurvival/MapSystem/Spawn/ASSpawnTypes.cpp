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

TArray<FTransform> ASSpawnRules::CollectNightCandidatePoints(TConstArrayView<FTransform> Points,
	TConstArrayView<FVector> Players, float Radius, TFunctionRef<bool(const FVector&)> IsSeen)
{
	TArray<FTransform> Candidates;
	for (const FTransform& Point : Points)
	{
		for (const FVector& Player : Players)
		{
			if (FVector::DistSquared2D(Point.GetLocation(), Player) <= FMath::Square(Radius))
			{
				if (!IsSeen(Point.GetLocation()))
				{
					Candidates.Add(Point);
				}
				// 플레이어 원이 겹쳐도 같은 지점을 다시 추가하지 않는다.
				break;
			}
		}
	}
	return Candidates;
}

int32 ASSpawnRules::GetNightChunkCount(int32 Total, float Percent)
{
	if (Total <= 0)
	{
		return 0;
	}
	return FMath::CeilToInt(FMath::Clamp(Total * static_cast<double>(Percent) / 100.0, 1.0, static_cast<double>(Total)));
}

int32 ASSpawnRules::AccumulateNightDue(int32 Due, int32 Chunk, int32 Pending)
{
	return static_cast<int32>(FMath::Min(static_cast<int64>(Due) + Chunk, static_cast<int64>(Pending)));
}
