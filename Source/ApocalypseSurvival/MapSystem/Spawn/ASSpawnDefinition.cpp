#include "MapSystem/Spawn/ASSpawnDefinition.h"

#include "MapSystem/Shared/ASMapDayRows.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

bool UASSpawnDefinition::ValidateDefinition(TArray<FString>& OutErrors) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();
	// CSV/JSON 가져오기에는 ClampMin이 적용되지 않으므로 여기서 범위를 다시 검사한다.
	const auto CheckNonNegative = [&OutErrors](float Value, const FString& Path)
	{
		if (!FMath::IsFinite(Value) || Value < 0.0f)
		{
			OutErrors.Add(Path + TEXT(" must be finite and >= 0."));
		}
	};

	CheckNonNegative(NightCircleRadius, AssetName + TEXT(": NightCircleRadius"));

	const bool bValidTable = NightWaveTable && NightWaveTable->GetRowStruct() == FASZoneNightWaveRow::StaticStruct();
	if (NightWaveTable && !bValidTable)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: NightWaveTable RowStruct must be %s."), *AssetName, *FASZoneNightWaveRow::StaticStruct()->GetName()));
	}
	if (bValidTable)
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
			ASMapDayRows::CheckDay(Row->Day, Path, Days, OutErrors);
			CheckNonNegative(Row->FirstSpawnDelay, Path + TEXT(" FirstSpawnDelay"));
			if (!FMath::IsFinite(Row->IntervalSeconds) || Row->IntervalSeconds < 0.1f)
			{
				OutErrors.Add(Path + TEXT(" IntervalSeconds must be finite and >= 0.1."));
			}
			if (Row->ReleaseCount < 1)
			{
				OutErrors.Add(Path + TEXT(" ReleaseCount must be >= 1."));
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
	if (!ValidateDefinition(Errors))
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
