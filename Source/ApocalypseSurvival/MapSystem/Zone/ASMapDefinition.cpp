#include "MapSystem/Zone/ASMapDefinition.h"

#include "MapSystem/Shared/ASMapCoords.h"
#include "MapSystem/Shared/ASMapDayRows.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UASMapDefinition::UASMapDefinition()
{
	const FLinearColor Colors[] = {
		FLinearColor(0.20f, 0.80f, 0.30f, 1.0f),
		FLinearColor(0.65f, 0.85f, 0.20f, 1.0f),
		FLinearColor(1.00f, 0.80f, 0.10f, 1.0f),
		FLinearColor(1.00f, 0.45f, 0.10f, 1.0f),
		FLinearColor(0.90f, 0.10f, 0.10f, 1.0f)
	};
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Colors); ++Index)
	{
		FASDangerLevelSettings& Level = DangerLevels.AddDefaulted_GetRef();
		Level.Color = Colors[Index];
		Level.NightSpawnMultiplier = Index + 1.0f;
	}
}

const FASZoneDangerScheduleRow* UASMapDefinition::FindDangerScheduleRow(int32 Day) const
{
	return ASMapDayRows::FindForDay<FASZoneDangerScheduleRow>(DangerScheduleTable, Day);
}

bool UASMapDefinition::ValidateDefinition(TArray<FString>& OutErrors) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();

	if (!IsValid(DangerScheduleTable))
	{
		OutErrors.Add(AssetName + TEXT(": DangerScheduleTable is required."));
	}
	else if (DangerScheduleTable->GetRowStruct() != FASZoneDangerScheduleRow::StaticStruct())
	{
		OutErrors.Add(AssetName + TEXT(": DangerScheduleTable RowStruct must be FASZoneDangerScheduleRow."));
	}
	else
	{
		TSet<int32> Days;
		if (DangerScheduleTable->GetRowMap().IsEmpty())
		{
			OutErrors.Add(AssetName + TEXT(": DangerScheduleTable needs at least one row."));
		}
		for (const auto& Pair : DangerScheduleTable->GetRowMap())
		{
			const FString RowPath = FString::Printf(TEXT("%s: DangerScheduleTable[%s]"), *AssetName, *Pair.Key.ToString());
			const FASZoneDangerScheduleRow* Row = reinterpret_cast<const FASZoneDangerScheduleRow*>(Pair.Value);
			if (!Row)
			{
				OutErrors.Add(RowPath + TEXT(" has no row data."));
				continue;
			}
			ASMapDayRows::CheckDay(Row->Day, RowPath, Days, OutErrors);
			if (!FMath::IsFinite(Row->RiseWeight) || Row->RiseWeight < 0.0f)
			{
				OutErrors.Add(RowPath + TEXT(" RiseWeight must be finite and >= 0."));
			}
			if (!FMath::IsFinite(Row->StayWeight) || Row->StayWeight < 0.0f)
			{
				OutErrors.Add(RowPath + TEXT(" StayWeight must be finite and >= 0."));
			}
			if (!FMath::IsFinite(Row->MaxDropWeight) || Row->MaxDropWeight < 0.0f)
			{
				OutErrors.Add(RowPath + TEXT(" MaxDropWeight must be finite and >= 0."));
			}
			if (!FMath::IsFinite(Row->PlayerZoneRiseMultiplier) || Row->PlayerZoneRiseMultiplier < 0.0f)
			{
				OutErrors.Add(RowPath + TEXT(" PlayerZoneRiseMultiplier must be finite and >= 0."));
			}
		}
		if (!Days.Contains(1))
		{
			OutErrors.Add(AssetName + TEXT(": DangerScheduleTable requires a Day 1 row."));
		}
	}

	if (!FMath::IsFinite(MapWorldMin.X) || !FMath::IsFinite(MapWorldMin.Y)
		|| !FMath::IsFinite(MapWorldMax.X) || !FMath::IsFinite(MapWorldMax.Y)
		|| MapWorldMax.X <= MapWorldMin.X || MapWorldMax.Y <= MapWorldMin.Y)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: MapWorldMax must be finite and greater than MapWorldMin."), *AssetName));
	}

	if (DangerLevels.Num() != ASMap::MaxDangerLevel)
	{
		OutErrors.Add(FString::Printf(TEXT("%s: DangerLevels needs %d entries."), *AssetName, ASMap::MaxDangerLevel));
	}
	for (int32 Index = 0; Index < DangerLevels.Num(); ++Index)
	{
		const float Multiplier = DangerLevels[Index].NightSpawnMultiplier;
		if (!FMath::IsFinite(Multiplier) || Multiplier < 0.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: DangerLevels[%d].NightSpawnMultiplier must be finite and >= 0."), *AssetName, Index));
		}
	}

	const auto CheckPlayerMultipliers = [&AssetName, &OutErrors](const TArray<float>& Multipliers, const TCHAR* PropertyName)
	{
		for (int32 Index = 0; Index < Multipliers.Num(); ++Index)
		{
			const float Multiplier = Multipliers[Index];
			if (!FMath::IsFinite(Multiplier) || Multiplier < 0.0f)
			{
				OutErrors.Add(FString::Printf(TEXT("%s: %s[%d] must be finite and >= 0."), *AssetName, PropertyName, Index));
			}
		}
	};
	CheckPlayerMultipliers(DangerRisePlayerCountMultipliers, TEXT("DangerRisePlayerCountMultipliers"));
	CheckPlayerMultipliers(DangerStayPlayerCountMultipliers, TEXT("DangerStayPlayerCountMultipliers"));

	for (int32 Index = 0; Index < ZonePassages.Num(); ++Index)
	{
		const FASZonePassage& Passage = ZonePassages[Index];
		if (Passage.ZoneA.IsNone() || Passage.ZoneB.IsNone() || Passage.ZoneA == Passage.ZoneB)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: ZonePassages[%d] needs two different zone IDs."), *AssetName, Index));
		}
		if (!FMath::IsFinite(Passage.Radius) || Passage.Radius <= 0.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: ZonePassages[%d].Radius must be finite and > 0."), *AssetName, Index));
		}
	}

	return OutErrors.Num() == InitialErrorCount;
}

FLinearColor UASMapDefinition::GetDangerColor(int32 DangerLevel) const
{
	if (DangerLevels.Num() == 0)
	{
		return FLinearColor::White;
	}

	const int32 Index = FMath::Clamp(DangerLevel - ASMap::MinDangerLevel, 0, DangerLevels.Num() - 1);
	return DangerLevels[Index].Color;
}

float UASMapDefinition::GetNightSpawnMultiplier(int32 DangerLevel) const
{
	const int32 Index = DangerLevel - ASMap::MinDangerLevel;
	return DangerLevels.IsValidIndex(Index) ? DangerLevels[Index].NightSpawnMultiplier : 0.0f;
}

float UASMapDefinition::GetDangerRisePlayerMultiplier(int32 PlayerCount) const
{
	const TArray<float>& Multipliers = DangerRisePlayerCountMultipliers;
	return PlayerCount <= 0 || Multipliers.IsEmpty() ? 1.0f : Multipliers[FMath::Min(PlayerCount, Multipliers.Num()) - 1];
}

float UASMapDefinition::GetDangerStayPlayerMultiplier(int32 PlayerCount) const
{
	const TArray<float>& Multipliers = DangerStayPlayerCountMultipliers;
	return PlayerCount <= 0 || Multipliers.IsEmpty() ? 1.0f : Multipliers[FMath::Min(PlayerCount, Multipliers.Num()) - 1];
}

FVector2D UASMapDefinition::WorldToMapUV(const FVector& WorldLocation) const
{
	return ASMapCoords::WorldToUV(FVector2D(WorldLocation), MapWorldMin, GetMapWorldSize());
}

#if WITH_EDITOR
EDataValidationResult UASMapDefinition::IsDataValid(FDataValidationContext& Context) const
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
