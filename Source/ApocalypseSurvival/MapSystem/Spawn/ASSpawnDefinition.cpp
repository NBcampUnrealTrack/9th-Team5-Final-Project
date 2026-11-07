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

	CheckNonNegative(NightCircleRadius, AssetName + TEXT(": NightCircleRadius"));
	if (DangerMultipliers.Num() != 5)
	{
		OutErrors.Add(AssetName + TEXT(": DangerMultipliers must have exactly 5 entries (danger 1..5)."));
	}
	for (int32 Index = 0; Index < DangerMultipliers.Num(); ++Index)
	{
		CheckNonNegative(DangerMultipliers[Index], FString::Printf(TEXT("%s: DangerMultipliers[%d]"), *AssetName, Index));
	}

	TSet<int32> GroupIndices;
	if (CheckTable(MonsterSpawnGroupTable, FASMonsterSpawnGroupDataRow::StaticStruct(), TEXT("MonsterSpawnGroupTable")))
	{
		for (const auto& Pair : MonsterSpawnGroupTable->GetRowMap())
		{
			const FASMonsterSpawnGroupDataRow* Row = reinterpret_cast<const FASMonsterSpawnGroupDataRow*>(Pair.Value);
			if (!Row)
			{
				continue;
			}
			// 런타임은 같은 GroupIndex의 첫 행만 쓰므로 어느 구성인지 모호해지지 않게 막는다.
			if (GroupIndices.Contains(Row->GroupIndex))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: MonsterSpawnGroupTable[%s] has duplicate GroupIndex %d."),
					*AssetName, *Pair.Key.ToString(), Row->GroupIndex));
			}
			GroupIndices.Add(Row->GroupIndex);
		}
	}
	const auto CheckGroup = [&OutErrors, &GroupIndices](int32 GroupIndex, const FString& Path)
	{
		if (GroupIndex < 0 || !GroupIndices.Contains(GroupIndex))
		{
			OutErrors.Add(FString::Printf(TEXT("%s MonsterGroupIndex %d does not exist in MonsterSpawnGroupTable."), *Path, GroupIndex));
		}
	};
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
			if (Row->ReleaseCount < 1)
			{
				OutErrors.Add(Path + TEXT(" ReleaseCount must be >= 1."));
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
