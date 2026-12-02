#include "MapSystem/Spawn/ASSpawnTypes.h"

#include "MapSystem/Spawn/ASSpawnPointTypes.h"
#include "Math/RandomStream.h"

#include <cmath>

TArray<ASSpawnRules::FASZoneChestPlacement> ASSpawnRules::PlanZoneChests(TConstArrayView<FASZoneChestRow> Rows,
	TConstArrayView<FASZoneChestPointEntry> Points, int32 Danger, FRandomStream& Random)
{
	TMap<int32, TArray<const FASZoneChestPointEntry*>> Groups;
	for (const FASZoneChestPointEntry& Point : Points)
	{
		if (Point.GroupId >= 1)
		{
			Groups.FindOrAdd(Point.GroupId).Add(&Point);
		}
	}
	TArray<int32> GroupIds;
	Groups.GetKeys(GroupIds);
	GroupIds.Sort();

	TArray<FASZoneChestPlacement> Placements;
	for (int32 GroupId : GroupIds)
	{
		TArray<const FASZoneChestRow*> Candidates;
		TArray<float> Weights;
		for (const FASZoneChestRow& Row : Rows)
		{
			if (Row.GroupId == GroupId && IsDangerInRange(Danger, Row.MinDanger, Row.MaxDanger))
			{
				Candidates.Add(&Row);
				Weights.Add(Row.Weight);
			}
		}
		const int32 CountRowIndex = PickWeightedIndex(Weights, Random);
		if (CountRowIndex == INDEX_NONE)
		{
			continue;
		}
		const FASZoneChestRow* CountRow = Candidates[CountRowIndex];
		TArray<const FASZoneChestPointEntry*>& GroupPoints = Groups.FindChecked(GroupId);
		const int32 Count = FMath::Clamp(Random.RandRange(CountRow->MinCount, CountRow->MaxCount), 0, GroupPoints.Num());
		if (Count <= 0)
		{
			continue;
		}
		for (int32 Index = GroupPoints.Num() - 1; Index > 0; --Index)
		{
			GroupPoints.Swap(Index, Random.RandRange(0, Index));
		}
		TArray<int32> PlacementIndices;
		PlacementIndices.Init(INDEX_NONE, Candidates.Num());
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const int32 RowIndex = PickWeightedIndex(Weights, Random);
			int32& PlacementIndex = PlacementIndices[RowIndex];
			if (PlacementIndex == INDEX_NONE)
			{
				PlacementIndex = Placements.AddDefaulted();
				Placements[PlacementIndex].Row = Candidates[RowIndex];
			}
			// 월드 위치와 회전만 사용해 구역·지점 스케일을 제거한다.
			const FTransform& Transform = GroupPoints[Index]->Transform;
			Placements[PlacementIndex].Transforms.Emplace(Transform.GetRotation(), Transform.GetLocation());
		}
	}
	return Placements;
}

bool ASSpawnRules::HasPlaceableChestGroup(TConstArrayView<FASZoneChestRow> Rows,
	TConstArrayView<FASZoneChestPointEntry> Points)
{
	return Points.ContainsByPredicate([Rows](const FASZoneChestPointEntry& Point)
	{
		return Point.GroupId >= 1 && Rows.ContainsByPredicate([&Point](const FASZoneChestRow& Row) { return Row.GroupId == Point.GroupId; });
	});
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

int32 ASSpawnRules::CountWaveRounds(float NightDuration, float StopBeforeEnd, float FirstDelay, float Interval)
{
	const double AvailableTime = static_cast<double>(NightDuration) - StopBeforeEnd - FirstDelay;
	if (!FMath::IsFinite(Interval) || Interval <= 0.0f || !FMath::IsFinite(AvailableTime) || AvailableTime < 0.0)
	{
		return 1;
	}
	return 1 + FMath::FloorToInt32(FMath::Min(AvailableTime / Interval, static_cast<double>(MAX_int32 - 1)));
}

TArray<int32> ASSpawnRules::CollectNightCandidatePoints(TConstArrayView<FTransform> Points,
	TConstArrayView<FVector> Players, float Radius, TFunctionRef<bool(const FVector&)> IsSeen, TArray<int32>* OutCoverage)
{
	TArray<int32> Candidates;
	if (OutCoverage)
	{
		OutCoverage->Reset();
	}
	const float RadiusSquared = FMath::Square(Radius);
	for (int32 Index = 0; Index < Points.Num(); ++Index)
	{
		const FVector Location = Points[Index].GetLocation();
		int32 Coverage = 0;
		for (const FVector& Player : Players)
		{
			if (FVector::DistSquared2D(Location, Player) <= RadiusSquared)
			{
				++Coverage;
			}
		}
		if (Coverage > 0 && !IsSeen(Location))
		{
			Candidates.Add(Index);
			if (OutCoverage)
			{
				OutCoverage->Add(Coverage);
			}
		}
	}
	return Candidates;
}

double ASSpawnRules::GetNightPointQuota(int32 Total, double PlayerMultiplier,
	int32 CandidateCount, int32 ReleaseCount, float DangerMultiplier, float OverlapWeight)
{
	if (Total <= 0 || !FMath::IsFinite(PlayerMultiplier) || PlayerMultiplier <= 0.0 || CandidateCount <= 0 || ReleaseCount <= 0 ||
		!FMath::IsFinite(DangerMultiplier) || DangerMultiplier < 0.0f || !FMath::IsFinite(OverlapWeight) || OverlapWeight < 0.0f)
	{
		return 0.0;
	}
	return static_cast<double>(Total) * PlayerMultiplier / CandidateCount / ReleaseCount * DangerMultiplier * OverlapWeight;
}

int32 ASSpawnRules::WholeUnitsDue(double Accumulator)
{
	return FMath::Max(0, FMath::FloorToInt(Accumulator + 1.0e-6));
}

TArray<int32> ASSpawnRules::AllocateWholeUnits(TConstArrayView<double> Accumulators, int32 UnitCount)
{
	TArray<int32> Counts;
	Counts.Init(0, Accumulators.Num());
	TArray<double> Remaining(Accumulators.GetData(), Accumulators.Num());
	for (int32 Due = UnitCount; Due > 0 && !Remaining.IsEmpty(); --Due)
	{
		int32 Best = 0;
		for (int32 Index = 1; Index < Remaining.Num(); ++Index)
		{
			if (Remaining[Index] > Remaining[Best])
			{
				Best = Index;
			}
		}
		++Counts[Best];
		Remaining[Best] -= 1.0;
	}
	return Counts;
}

double ASSpawnRules::EstimateCampRespawnTime(double SpawnAt, double Now, bool bDay, double PhaseEnd,
	double DayDuration, double NightDuration)
{
	const double End = FMath::Max(PhaseEnd, Now);
	if (bDay && SpawnAt <= End)
	{
		return FMath::Max(SpawnAt, Now);
	}

	DayDuration = FMath::Max(0.0, DayDuration);
	NightDuration = FMath::Max(0.0, NightDuration);
	const double NextDayStart = End + (bDay ? NightDuration : 0.0);
	const double CycleDuration = DayDuration + NightDuration;
	if (CycleDuration <= 0.0 || SpawnAt <= NextDayStart)
	{
		return FMath::Max(SpawnAt, NextDayStart);
	}

	// 다음 낮부터 완전한 낮·밤 주기를 건너뛰고 남은 시간이 밤이면 다음 낮까지 기다린다.
	const double CycleOffset = std::fmod(SpawnAt - NextDayStart, CycleDuration);
	return CycleOffset <= DayDuration ? SpawnAt : SpawnAt + (CycleDuration - CycleOffset);
}
