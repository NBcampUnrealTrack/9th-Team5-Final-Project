#include "MapSystem/Spawn/ASSpawnDefinition.h"

#include "Core/Spawn/ASMonsterSpawnGroupData.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UASSpawnDefinition::Validate(TArray<FString>& OutErrors) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();
	const auto CheckTable = [&OutErrors, &AssetName](const UDataTable* Table, const UScriptStruct* RowStruct, const TCHAR* Name)
	{
		if (!Table)
		{
			return false;
		}
		if (Table->GetRowStruct() != RowStruct)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: %s RowStruct must be %s."), *AssetName, Name, *RowStruct->GetName()));
			return false;
		}
		return true;
	};
	// CSV/JSON 가져오기에는 ClampMin이 적용되지 않으므로 여기서 범위를 다시 검사한다.
	const auto CheckNonNegative = [&OutErrors](float Value, const FString& Path)
	{
		if (!FMath::IsFinite(Value) || Value < 0.0f)
		{
			OutErrors.Add(Path + TEXT(" must be finite and >= 0."));
		}
	};

	CheckNonNegative(DayCircleRadius, AssetName + TEXT(": DayCircleRadius"));
	CheckNonNegative(NightCircleRadius, AssetName + TEXT(": NightCircleRadius"));
	CheckNonNegative(DaySpawnInterval, AssetName + TEXT(": DaySpawnInterval"));
	CheckNonNegative(PointReuseCooldown, AssetName + TEXT(": PointReuseCooldown"));
	CheckNonNegative(FieldDespawnDelay, AssetName + TEXT(": FieldDespawnDelay"));
	if (MaxSpawnPointsPerCycle < 1 || MaxFieldMonstersPerPlayer < 0 || MaxFieldMonstersTotal < 0)
	{
		OutErrors.Add(AssetName + TEXT(": MaxSpawnPointsPerCycle must be >= 1 and field monster limits must be >= 0."));
	}

	TSet<int32> GroupIndices;
	if (CheckTable(MonsterSpawnGroupTable, FASMonsterSpawnGroupDataRow::StaticStruct(), TEXT("MonsterSpawnGroupTable")))
	{
		for (const auto& Pair : MonsterSpawnGroupTable->GetRowMap())
		{
			const FASMonsterSpawnGroupDataRow* Row = reinterpret_cast<const FASMonsterSpawnGroupDataRow*>(Pair.Value);
			if (Row)
			{
				GroupIndices.Add(Row->GroupIndex);
			}
		}
	}
	const auto CheckGroup = [&OutErrors, &GroupIndices](int32 GroupIndex, const FString& Path)
	{
		if (GroupIndex < 0 || !GroupIndices.Contains(GroupIndex))
		{
			OutErrors.Add(FString::Printf(TEXT("%s MonsterGroupIndex %d does not exist in MonsterSpawnGroupTable."), *Path, GroupIndex));
		}
	};
	const auto CheckCandidate = [&OutErrors, &CheckGroup, &CheckNonNegative](int32 GroupIndex, int32 MinDanger, int32 MaxDanger, float Weight, const FString& Path)
	{
		CheckGroup(GroupIndex, Path);
		if (MinDanger < 1 || MaxDanger > 5 || MinDanger > MaxDanger)
		{
			OutErrors.Add(Path + TEXT(" requires 1 <= MinDanger <= MaxDanger <= 5."));
		}
		CheckNonNegative(Weight, Path + TEXT(" Weight"));
	};

	if (CheckTable(ZoneMonsterSpawnTable, FASZoneMonsterSpawnRow::StaticStruct(), TEXT("ZoneMonsterSpawnTable")))
	{
		for (const auto& Pair : ZoneMonsterSpawnTable->GetRowMap())
		{
			const FString Path = FString::Printf(TEXT("%s: ZoneMonsterSpawnTable[%s]"), *AssetName, *Pair.Key.ToString());
			const FASZoneMonsterSpawnRow* Row = reinterpret_cast<const FASZoneMonsterSpawnRow*>(Pair.Value);
			if (!Row)
			{
				OutErrors.Add(Path + TEXT(" has no row data."));
				continue;
			}
			CheckCandidate(Row->MonsterGroupIndex, Row->MinDanger, Row->MaxDanger, Row->Weight, Path);
		}
	}
	if (CheckTable(CampTable, FASZoneCampRow::StaticStruct(), TEXT("CampTable")))
	{
		TSet<int32> CampIds;
		for (const auto& Pair : CampTable->GetRowMap())
		{
			const FString Path = FString::Printf(TEXT("%s: CampTable[%s]"), *AssetName, *Pair.Key.ToString());
			const FASZoneCampRow* Row = reinterpret_cast<const FASZoneCampRow*>(Pair.Value);
			if (!Row)
			{
				OutErrors.Add(Path + TEXT(" has no row data."));
				continue;
			}
			if (Row->CampId < 1)
			{
				OutErrors.Add(Path + TEXT(" CampId must be >= 1."));
			}
			if (CampIds.Contains(Row->CampId))
			{
				OutErrors.Add(Path + TEXT(" has duplicate CampId."));
			}
			CampIds.Add(Row->CampId);
			CheckNonNegative(Row->FirstSpawnDelay, Path + TEXT(" FirstSpawnDelay"));
			CheckNonNegative(Row->RespawnSeconds, Path + TEXT(" RespawnSeconds"));
			for (int32 Index = 0; Index < Row->Candidates.Num(); ++Index)
			{
				const FASZoneCampCandidate& Candidate = Row->Candidates[Index];
				CheckCandidate(Candidate.MonsterGroupIndex, Candidate.MinDanger, Candidate.MaxDanger, Candidate.Weight,
					FString::Printf(TEXT("%s Candidates[%d]"), *Path, Index));
			}
		}
	}
	if (CheckTable(NightWaveTable, FASZoneNightWaveRow::StaticStruct(), TEXT("NightWaveTable")))
	{
		TSet<int32> Days;
		for (const auto& Pair : NightWaveTable->GetRowMap())
		{
			const FString Path = FString::Printf(TEXT("%s: NightWaveTable[%s]"), *AssetName, *Pair.Key.ToString());
			const FASZoneNightWaveRow* Row = reinterpret_cast<const FASZoneNightWaveRow*>(Pair.Value);
			if (!Row)
			{
				OutErrors.Add(Path + TEXT(" has no row data."));
				continue;
			}
			if (Row->Day < 1)
			{
				OutErrors.Add(Path + TEXT(" Day must be >= 1."));
			}
			if (Days.Contains(Row->Day))
			{
				OutErrors.Add(Path + TEXT(" has duplicate Day."));
			}
			Days.Add(Row->Day);
			CheckNonNegative(Row->FirstSpawnDelay, Path + TEXT(" FirstSpawnDelay"));
			if (!FMath::IsFinite(Row->IntervalSeconds) || Row->IntervalSeconds < 0.1f)
			{
				OutErrors.Add(Path + TEXT(" IntervalSeconds must be finite and >= 0.1."));
			}
			if (!FMath::IsFinite(Row->PercentPerInterval) || Row->PercentPerInterval <= 0.0f || Row->PercentPerInterval > 100.0f)
			{
				OutErrors.Add(Path + TEXT(" PercentPerInterval must be finite and in (0,100]."));
			}
			for (int32 Index = 0; Index < Row->MonsterGroups.Num(); ++Index)
			{
				const FASZoneNightWaveGroup& Group = Row->MonsterGroups[Index];
				const FString GroupPath = FString::Printf(TEXT("%s MonsterGroups[%d]"), *Path, Index);
				CheckGroup(Group.MonsterGroupIndex, GroupPath);
				if (Group.RepeatCount < 1)
				{
					OutErrors.Add(GroupPath + TEXT(" RepeatCount must be >= 1."));
				}
			}
		}
	}
	return OutErrors.Num() == InitialErrorCount;
}

#if WITH_EDITOR
EDataValidationResult UASSpawnDefinition::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	TArray<FString> Errors;
	if (!Validate(Errors))
	{
		for (const FString& Error : Errors)
		{
			Context.AddError(FText::FromString(Error));
		}
		Result = EDataValidationResult::Invalid;
	}

	return Result;
}
#endif
