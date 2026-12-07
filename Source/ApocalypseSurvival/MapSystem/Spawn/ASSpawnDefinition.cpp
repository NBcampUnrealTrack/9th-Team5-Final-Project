#include "MapSystem/Spawn/ASSpawnDefinition.h"

#include "MapSystem/Shared/ASMapDayRows.h"
#include "MapSystem/Spawn/ASSpawnTypes.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

float UASSpawnDefinition::GetNightPlayerMultiplier(int32 PlayerCount) const
{
	if (PlayerCount <= 0)
	{
		return 0.0f;
	}
	if (NightPlayerCountMultipliers.IsEmpty())
	{
		return static_cast<float>(PlayerCount);
	}
	if (PlayerCount <= NightPlayerCountMultipliers.Num())
	{
		return NightPlayerCountMultipliers[PlayerCount - 1];
	}
	// 표보다 많은 인원은 마지막 값을 인원 비율로 늘린다.
	return NightPlayerCountMultipliers.Last() * PlayerCount / NightPlayerCountMultipliers.Num();
}

float UASSpawnDefinition::GetNightOverlapWeight(int32 Coverage) const
{
	if (Coverage <= 0)
	{
		return 0.0f;
	}
	if (NightOverlapWeights.IsEmpty())
	{
		return 1.0f;
	}
	return Coverage <= NightOverlapWeights.Num() ? NightOverlapWeights[Coverage - 1] : NightOverlapWeights.Last();
}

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
	CheckNonNegative(NightSpawnStopBeforeEndSeconds, AssetName + TEXT(": NightSpawnStopBeforeEndSeconds"));
	CheckNonNegative(AwakenedCampRespawnSeconds, AssetName + TEXT(": AwakenedCampRespawnSeconds"));
	CheckNonNegative(VirtualizeDelay, AssetName + TEXT(": VirtualizeDelay"));
	for (int32 Index = 0; Index < NightPlayerCountMultipliers.Num(); ++Index)
	{
		CheckNonNegative(NightPlayerCountMultipliers[Index], FString::Printf(TEXT("%s: NightPlayerCountMultipliers[%d]"), *AssetName, Index));
	}
	for (int32 Index = 0; Index < NightOverlapWeights.Num(); ++Index)
	{
		CheckNonNegative(NightOverlapWeights[Index], FString::Printf(TEXT("%s: NightOverlapWeights[%d]"), *AssetName, Index));
	}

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

	if (NightWaveTable && NightWaveTable->GetRowStruct() == FASZoneNightWaveRow::StaticStruct())
	{
		for (const auto& Pair : NightWaveTable->GetRowMap())
		{
			const FASZoneNightWaveRow* Row = reinterpret_cast<const FASZoneNightWaveRow*>(Pair.Value);
			if (!Row)
			{
				continue;
			}
			for (int32 Index = 0; Index < Row->Units.Num(); ++Index)
			{
				const FASMonsterSpawnGroupUnitEntry& Unit = Row->Units[Index];
				if (Unit.Count < 0 || (Unit.Count > 0 && Unit.GetSpawnAssetPath().IsNull()))
				{
					Context.AddWarning(FText::FromString(FString::Printf(TEXT("%s: NightWaveTable[%s].Units[%d] %s."),
						*GetName(), *Pair.Key.ToString(), Index, Unit.Count < 0
							? TEXT("has Count < 0") : TEXT("needs a spawn asset for its backend when Count > 0"))));
				}
			}
		}
	}

	return Result;
}
#endif
