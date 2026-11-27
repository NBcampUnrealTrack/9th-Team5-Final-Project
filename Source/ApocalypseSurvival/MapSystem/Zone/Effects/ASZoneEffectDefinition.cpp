#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"

#include "Core/Team/ASTeamTypes.h"
#include "GameplayEffect.h"
#include "MapSystem/Zone/Effects/ASZoneStaminaRegenCalculation.h"
#include "NativeGameplayTags.h"
#include "Templates/Tuple.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "ASZoneEffect"

namespace ASZoneEffectDefinitionPrivate
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MoveSpeedTag, "Data.Zone.MoveSpeedMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AttackPowerTag, "Data.Zone.AttackPowerMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DamageReductionTag, "Data.Zone.DamageReduction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VisionRadiusTag, "Data.Zone.VisionRadiusMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(StaminaRegenReductionTag, "Data.Zone.StaminaRegenReduction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PoisonDamageTag, "Data.Zone.PoisonDamage");

	// GE가 SetByCaller로 읽는 값을 모은다. 이름(DataName)으로만 읽는 값은 행에서 넣을 수 없어 따로 모은다.
	void CollectSetByCaller(const FGameplayEffectModifierMagnitude& Magnitude, TSet<FGameplayTag>& OutTags, TSet<FName>& OutNames)
	{
		if (Magnitude.GetMagnitudeCalculationType() == EGameplayEffectMagnitudeCalculation::CustomCalculationClass)
		{
			const UClass* CalculationClass = Magnitude.GetCustomMagnitudeCalculationClass().Get();
			if (CalculationClass && CalculationClass->IsChildOf(UASZoneStaminaRegenCalculation::StaticClass()))
			{
				OutTags.Add(StaminaRegenReductionTag);
			}
			return;
		}
		if (Magnitude.GetMagnitudeCalculationType() != EGameplayEffectMagnitudeCalculation::SetByCaller)
		{
			return;
		}
		const FSetByCallerFloat& SetByCaller = Magnitude.GetSetByCallerFloat();
		if (SetByCaller.DataTag.IsValid())
		{
			OutTags.Add(SetByCaller.DataTag);
		}
		else
		{
			OutNames.Add(SetByCaller.DataName);
		}
	}
}

UASZoneEffectDefinition::UASZoneEffectDefinition()
{
	using namespace ASZoneEffectDefinitionPrivate;

	// 표시 설정을 저장하기 전에 만든 정의 에셋에도 기본 표시를 제공한다.
	Displays.Add(MoveSpeedTag, { LOCTEXT("MoveSpeed", "이동 속도") });
	Displays.Add(AttackPowerTag, { LOCTEXT("AttackPower", "공격력") });
	Displays.Add(DamageReductionTag, { LOCTEXT("DamageTaken", "받는 피해"), true, true, false });
	Displays.Add(VisionRadiusTag, { LOCTEXT("VisionRadius", "시야 반경") });
	Displays.Add(StaminaRegenReductionTag, { LOCTEXT("StaminaRegen", "스태미나 회복"), true, true, true });
	Displays.Add(PoisonDamageTag, { LOCTEXT("PoisonDamage", "체력"), false, false, true, true, LOCTEXT("PerSecond", "/초") });
}

bool FASZoneEffectRow::GetValueForLevel(int32 DangerLevel, float& OutValue) const
{
	if (DangerLevel < ASMap::MinDangerLevel || DangerLevel > ASMap::MaxDangerLevel)
	{
		return false;
	}
	const float Values[] = { Level1, Level2, Level3, Level4, Level5 };
	const float Value = Values[DangerLevel - ASMap::MinDangerLevel];
	if (!FMath::IsFinite(Value))
	{
		return false;
	}
	OutValue = Value;
	return true;
}

bool FASZoneEffectRow::MatchesPhaseAndSandstorm(const FASZoneEffectContext& Context) const
{
	return (!bOnlyDuringSandstorm || Context.bSandstorm)
		&& (Phase == EASZoneEffectPhase::Any
			|| (Phase == EASZoneEffectPhase::Day && Context.Phase == EGamePhase::Day)
			|| (Phase == EASZoneEffectPhase::Night && Context.Phase == EGamePhase::Night));
}

EASZoneEffectTarget UASZoneEffectDefinition::GetTargetForTeam(uint8 TeamId)
{
	if (TeamId == ASTeam::PlayerTeamId)
	{
		return EASZoneEffectTarget::Players;
	}
	if (TeamId == ASTeam::MonsterTeamId)
	{
		return EASZoneEffectTarget::Monsters;
	}
	return EASZoneEffectTarget::All;
}

bool UASZoneEffectDefinition::FindRows(FName ZoneId, EASZoneEffectTarget Target, TArray<FASZoneEffectGroup>& OutGroups) const
{
	OutGroups.Reset();
	if (!IsValid(ZoneEffectTable) || ZoneEffectTable->GetRowStruct() != FASZoneEffectRow::StaticStruct())
	{
		return false;
	}

	TArray<const FASZoneEffectRow*> ExactRows;
	TArray<const FASZoneEffectRow*> FallbackRows;
	for (const auto& Pair : ZoneEffectTable->GetRowMap())
	{
		const FASZoneEffectRow* Row = reinterpret_cast<const FASZoneEffectRow*>(Pair.Value);
		if (!Row || Row->ZoneId != ZoneId)
		{
			continue;
		}
		if (Row->Target == Target)
		{
			ExactRows.Add(Row);
		}
		else if (Row->Target == EASZoneEffectTarget::All)
		{
			FallbackRows.Add(Row);
		}
	}

	// 대상 대체는 GE별 조건을 검사하기 전에 구역 단위로 결정한다.
	for (const FASZoneEffectRow* Row : ExactRows.IsEmpty() ? FallbackRows : ExactRows)
	{
		FASZoneEffectGroup* Group = OutGroups.FindByPredicate([Row](const FASZoneEffectGroup& Candidate)
		{
			return Candidate[0]->Effect == Row->Effect;
		});
		(Group ? *Group : OutGroups.AddDefaulted_GetRef()).Add(Row);
	}
	return !OutGroups.IsEmpty();
}

void UASZoneEffectDefinition::BuildDisplayLines(FName ZoneId, int32 DangerLevel, EASZoneEffectTarget Target,
	const FASZoneEffectContext& Context, TArray<FASZoneEffectDisplayLine>& OutLines) const
{
	OutLines.Reset();
	if (ZoneId.IsNone())
	{
		return;
	}
	struct FTotal
	{
		FGameplayTag Tag;
		float Sum = 0.0f;
	};
	TArray<FTotal> Totals;
	TArray<FASZoneEffectGroup> Groups;
	for (const FName GroupZoneId : { FName(NAME_None), ZoneId })
	{
		FindRows(GroupZoneId, Target, Groups);
		for (const FASZoneEffectGroup& Group : Groups)
		{
			if (!Group[0]->MatchesPhaseAndSandstorm(Context))
			{
				continue;
			}

			for (const FASZoneEffectRow* Row : Group)
			{
				float Value = 0.0f;
				if (!Row->DataTag.IsValid() || !Row->GetValueForLevel(DangerLevel, Value))
				{
					continue;
				}
				FTotal* Total = Totals.FindByPredicate([Row](const FTotal& Candidate)
				{
					return Candidate.Tag == Row->DataTag;
				});
				if (!Total)
				{
					Total = &Totals.AddDefaulted_GetRef();
					Total->Tag = Row->DataTag;
				}

				const FASZoneEffectDisplay* Display = Displays.Find(Row->DataTag);
				// 배율은 1을 뺀 차이를 더한다(MultiplyAdditive).
				Total->Sum += Display && (Display->bFlat || Display->bAdditive) ? Value : Value - 1.0f;
			}
		}
	}

	for (const FTotal& Total : Totals)
	{
		const FASZoneEffectDisplay* Display = Displays.Find(Total.Tag);
		const bool bFlat = Display && Display->bFlat;
		const double Rounded = bFlat ? FMath::RoundHalfFromZero(Total.Sum * 10.0f) / 10.0
			: FMath::RoundHalfFromZero(Total.Sum * 100.0f);
		const double DisplayValue = Display && Display->bInvertSign ? -Rounded : Rounded;
		if (!FMath::IsFinite(DisplayValue) || DisplayValue == 0.0)
		{
			continue;
		}
		FASZoneEffectDisplayLine& Line = OutLines.AddDefaulted_GetRef();
		Line.DataTag = Total.Tag;
		Line.DisplayValue = DisplayValue;
		Line.bBeneficial = (DisplayValue > 0.0) == (!Display || Display->bHigherIsBetter);
		const FText Label = Display && !Display->Label.IsEmpty() ? Display->Label : FText::FromName(Total.Tag.GetTagLeafName());
		FNumberFormattingOptions Format;
		Format.MinimumFractionalDigits = 0;
		Format.MaximumFractionalDigits = bFlat ? 1 : 0;
		Line.Text = FText::Format(LOCTEXT("DisplayLine", "{0} {1}{2}{3}{4}"), Label,
			FText::FromString(DisplayValue > 0.0 ? TEXT("+") : TEXT("-")), FText::AsNumber(FMath::Abs(DisplayValue), &Format),
			bFlat ? FText::GetEmpty() : LOCTEXT("PercentUnit", "%"), Display ? Display->Suffix : FText::GetEmpty());
	}
}

bool UASZoneEffectDefinition::ValidateDefinition(TArray<FString>& OutErrors) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();
	if (ZoneEffectTable)
	{
		if (ZoneEffectTable->GetRowStruct() != FASZoneEffectRow::StaticStruct())
		{
			OutErrors.Add(FString::Printf(TEXT("%s: ZoneEffectTable '%s' RowStruct must be FASZoneEffectRow."),
				*AssetName, *ZoneEffectTable->GetName()));
		}
		else
		{
			// 같은 구역/대상/GE의 행은 조건이 같고 태그가 서로 달라야 한다.
			struct FGroupValidation
			{
				const FASZoneEffectRow* FirstRow = nullptr;
				TSet<FGameplayTag> DataTags;
				int32 RowCount = 0;
				bool bHasEmptyDataTag = false;
			};
			using FGroupKey = TTuple<FName, EASZoneEffectTarget, TSubclassOf<UGameplayEffect>>;
			TMap<FGroupKey, FGroupValidation> Groups;
			for (const auto& Pair : ZoneEffectTable->GetRowMap())
			{
				const FString RowPath = FString::Printf(TEXT("%s: ZoneEffectTable[%s]"), *AssetName, *Pair.Key.ToString());
				const FASZoneEffectRow* Row = reinterpret_cast<const FASZoneEffectRow*>(Pair.Value);
				if (!Row)
				{
					OutErrors.Add(RowPath + TEXT(" has no row data."));
					continue;
				}
				if (!Row->Effect)
				{
					OutErrors.Add(RowPath + TEXT(" has no Effect."));
				}
				else if (Row->Effect.GetDefaultObject()->DurationPolicy != EGameplayEffectDurationType::Infinite)
				{
					OutErrors.Add(RowPath + TEXT(" Effect must have Infinite duration (periodic effects are allowed)."));
				}
				if (Row->Effect && Row->Effect.GetDefaultObject()->GetStackingType() != EGameplayEffectStackingType::None)
				{
					OutErrors.Add(RowPath + TEXT(" Effect must have no stacking (StackingType must be None)."));
				}
				FGroupValidation& Group = Groups.FindOrAdd(FGroupKey(Row->ZoneId, Row->Target, Row->Effect));
				if (Group.FirstRow && (Group.FirstRow->Phase != Row->Phase
					|| Group.FirstRow->bOnlyDuringSandstorm != Row->bOnlyDuringSandstorm))
				{
					OutErrors.Add(RowPath + TEXT(" has different conditions in the same (ZoneId, Target, Effect) group."));
				}
				if (!Group.FirstRow)
				{
					Group.FirstRow = Row;
				}
				++Group.RowCount;
				if (Row->DataTag.IsValid())
				{
					if (Group.DataTags.Contains(Row->DataTag))
					{
						OutErrors.Add(RowPath + TEXT(" has duplicate DataTag in the same (ZoneId, Target, Effect) group."));
					}
					Group.DataTags.Add(Row->DataTag);
				}
				else
				{
					Group.bHasEmptyDataTag = true;
				}
				for (int32 Level = ASMap::MinDangerLevel; Level <= ASMap::MaxDangerLevel; ++Level)
				{
					float Value = 0.0f;
					if (!Row->GetValueForLevel(Level, Value))
					{
						OutErrors.Add(FString::Printf(TEXT("%s.Level%d must be finite."), *RowPath, Level));
					}
				}
			}
			for (const auto& Pair : Groups)
			{
				const FGroupValidation& Group = Pair.Value;
				const FString GroupPath = FString::Printf(TEXT("%s: ZoneEffectTable group (ZoneId=%s, Target=%s, Effect=%s)"),
					*AssetName, *Pair.Key.Get<0>().ToString(),
					*StaticEnum<EASZoneEffectTarget>()->GetNameStringByValue(static_cast<int64>(Pair.Key.Get<1>())),
					*GetNameSafe(Pair.Key.Get<2>().Get()));
				if (Group.bHasEmptyDataTag && Group.RowCount > 1)
				{
					OutErrors.Add(GroupPath + TEXT(" has an empty DataTag with more than one row."));
				}

				// 넣지 않은 SetByCaller 값은 0이 되어 곱셈 modifier가 능력치를 0이나 음수로 만든다.
				const TSubclassOf<UGameplayEffect>& EffectClass = Pair.Key.Get<2>();
				const UGameplayEffect* Effect = EffectClass ? EffectClass.GetDefaultObject() : nullptr;
				if (!Effect)
				{
					continue;
				}
				TSet<FGameplayTag> RequiredTags;
				TSet<FName> RequiredNames;
				for (const FGameplayModifierInfo& Modifier : Effect->Modifiers)
				{
					ASZoneEffectDefinitionPrivate::CollectSetByCaller(Modifier.ModifierMagnitude, RequiredTags, RequiredNames);
				}
				for (const FGameplayEffectExecutionDefinition& Execution : Effect->Executions)
				{
					for (const FGameplayEffectExecutionScopedModifierInfo& Modifier : Execution.CalculationModifiers)
					{
						ASZoneEffectDefinitionPrivate::CollectSetByCaller(Modifier.ModifierMagnitude, RequiredTags, RequiredNames);
					}
				}
				for (const FGameplayTag& Tag : RequiredTags)
				{
					if (!Group.DataTags.Contains(Tag))
					{
						OutErrors.Add(FString::Printf(TEXT("%s Effect '%s' reads SetByCaller '%s', but no row in the group sets it (the value would be 0)."),
							*GroupPath, *Effect->GetClass()->GetName(), *Tag.ToString()));
					}
				}
				for (const FName& Name : RequiredNames)
				{
					OutErrors.Add(FString::Printf(TEXT("%s Effect '%s' reads SetByCaller by name '%s'; zone effect rows can only set DataTags."),
						*GroupPath, *Effect->GetClass()->GetName(), *Name.ToString()));
				}
			}
		}
	}
	const bool bValidUpdateInterval = FMath::IsFinite(UpdateInterval) && UpdateInterval > 0.0f;
	if (!bValidUpdateInterval)
	{
		OutErrors.Add(AssetName + TEXT(": UpdateInterval must be finite and greater than 0."));
	}
	const auto ValidateSandstormTime = [&OutErrors, &AssetName](const TCHAR* Field, float Value)
	{
		if (!FMath::IsFinite(Value) || Value <= 0.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: Sandstorm.%s must be finite and greater than 0."), *AssetName, Field));
		}
	};
	ValidateSandstormTime(TEXT("MinIntervalSeconds"), Sandstorm.MinIntervalSeconds);
	ValidateSandstormTime(TEXT("MaxIntervalSeconds"), Sandstorm.MaxIntervalSeconds);
	ValidateSandstormTime(TEXT("DurationSeconds"), Sandstorm.DurationSeconds);
	ValidateSandstormTime(TEXT("WarningSeconds"), Sandstorm.WarningSeconds);
	if (bValidUpdateInterval && FMath::IsFinite(Sandstorm.DurationSeconds) && Sandstorm.DurationSeconds > 0.0f
		&& Sandstorm.DurationSeconds < UpdateInterval)
	{
		OutErrors.Add(AssetName + TEXT(": Sandstorm.DurationSeconds must be greater than or equal to UpdateInterval."));
	}
	if (Sandstorm.MinIntervalSeconds > Sandstorm.MaxIntervalSeconds)
	{
		OutErrors.Add(AssetName + TEXT(": Sandstorm.MinIntervalSeconds must be less than or equal to MaxIntervalSeconds."));
	}
	return OutErrors.Num() == InitialErrorCount;
}

#if WITH_EDITOR
EDataValidationResult UASZoneEffectDefinition::IsDataValid(FDataValidationContext& Context) const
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

#undef LOCTEXT_NAMESPACE
