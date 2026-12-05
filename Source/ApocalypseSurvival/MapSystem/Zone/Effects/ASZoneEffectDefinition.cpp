#include "MapSystem/Zone/Effects/ASZoneEffectDefinition.h"

#include "Core/Team/ASTeamTypes.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "GenericTeamAgentInterface.h"
#include "MapSystem/Zone/Effects/ASRadiationAttributeSet.h"
#include "MapSystem/Zone/Effects/ASZoneStrikeMarker.h"
#include "MapSystem/Zone/Effects/ASZoneStaminaRegenCalculation.h"
#include "NativeGameplayTags.h"
#include "Templates/Tuple.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#define LOCTEXT_NAMESPACE "ASZoneEffect"

namespace ASZoneEffectTags
{
	UE_DEFINE_GAMEPLAY_TAG(RadiationGainTag, "Data.Zone.RadiationGain");
	UE_DEFINE_GAMEPLAY_TAG(RadiationDamageTag, "Data.Zone.RadiationDamage");

	UE_DEFINE_GAMEPLAY_TAG_STATIC(MoveSpeedTag, "Data.Zone.MoveSpeedMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AttackPowerTag, "Data.Zone.AttackPowerMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(DamageReductionTag, "Data.Zone.DamageReduction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(VisionRadiusTag, "Data.Zone.VisionRadiusMultiplier");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(StaminaRegenReductionTag, "Data.Zone.StaminaRegenReduction");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PoisonDamageTag, "Data.Zone.PoisonDamage");
}

namespace ASZoneEffectDefinitionPrivate
{
	// GE가 SetByCaller로 읽는 값을 모은다. 이름(DataName)으로만 읽는 값은 행에서 넣을 수 없어 따로 모은다.
	void CollectSetByCaller(const FGameplayEffectModifierMagnitude& Magnitude, TSet<FGameplayTag>& OutTags, TSet<FName>& OutNames)
	{
		if (Magnitude.GetMagnitudeCalculationType() == EGameplayEffectMagnitudeCalculation::CustomCalculationClass)
		{
			const UClass* CalculationClass = Magnitude.GetCustomMagnitudeCalculationClass().Get();
			if (CalculationClass && CalculationClass->IsChildOf(UASZoneStaminaRegenCalculation::StaticClass()))
			{
				OutTags.Add(ASZoneEffectTags::StaminaRegenReductionTag);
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
	using namespace ASZoneEffectTags;

	// 표시 설정을 저장하기 전에 만든 정의 에셋에도 기본 표시를 제공한다.
	Displays.Add(MoveSpeedTag, { LOCTEXT("MoveSpeed", "이동 속도") });
	Displays.Add(AttackPowerTag, { LOCTEXT("AttackPower", "공격력") });
	Displays.Add(DamageReductionTag, { LOCTEXT("DamageTaken", "받는 피해"), true, true, false });
	Displays.Add(VisionRadiusTag, { LOCTEXT("VisionRadius", "시야 반경") });
	Displays.Add(StaminaRegenReductionTag, { LOCTEXT("StaminaRegen", "스태미나 회복"), true, true, true });
	Displays.Add(PoisonDamageTag, { LOCTEXT("PoisonDamage", "체력 매초"), false, false, true, true });
	Displays.Add(RadiationGainTag, { LOCTEXT("Radiation", "방사능 매초"), false, false, false, true });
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

bool FASZoneEffectRow::MatchesConditions(const FASZoneEffectContext& Context) const
{
	return (RequiredEvent.IsNone() || Context.ActiveEvents.Contains(RequiredEvent))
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

EASZoneEffectTarget UASZoneEffectDefinition::GetTargetForPawn(const APawn* Pawn)
{
	const IGenericTeamAgentInterface* TeamAgent = Cast<IGenericTeamAgentInterface>(Pawn);
	if (!TeamAgent && Pawn)
	{
		TeamAgent = Cast<IGenericTeamAgentInterface>(Pawn->GetController());
	}
	return GetTargetForTeam(TeamAgent ? TeamAgent->GetGenericTeamId().GetId() : FGenericTeamId::NoTeam.GetId());
}

float FASZoneStrikeSettings::GetMarkIntervalForLevel(int32 DangerLevel) const
{
	// 감소량을 설정하지 않은 기존 에셋은 위험도와 관계없이 기존 간격을 유지한다.
	if (MarkIntervalStepSeconds == 0.0f || DangerLevel <= ASMap::MinDangerLevel || DangerLevel > ASMap::MaxDangerLevel)
	{
		return MarkIntervalSeconds;
	}
	return FMath::Max(MinMarkIntervalSeconds,
		MarkIntervalSeconds - MarkIntervalStepSeconds * (DangerLevel - ASMap::MinDangerLevel));
}

float FASZoneStrikeSettings::GetDamageForLevel(int32 DangerLevel) const
{
	const float Values[] = { Level1, Level2, Level3, Level4, Level5 };
	return DangerLevel >= ASMap::MinDangerLevel && DangerLevel <= ASMap::MaxDangerLevel
		? Values[DangerLevel - ASMap::MinDangerLevel] : 0.0f;
}

bool FASZoneEventWindSettings::IsValid() const
{
	return FMath::IsFinite(MinSpeed) && FMath::IsFinite(MaxSpeed) && MinSpeed >= 0.01f && MinSpeed <= MaxSpeed
		&& FMath::IsFinite(MinGustIntervalSeconds) && FMath::IsFinite(MaxGustIntervalSeconds)
		&& MinGustIntervalSeconds >= 0.1f && MinGustIntervalSeconds <= MaxGustIntervalSeconds
		&& FMath::IsFinite(MinGustChangeSeconds) && FMath::IsFinite(MaxGustChangeSeconds)
		&& MinGustChangeSeconds >= 0.01f && MinGustChangeSeconds <= MaxGustChangeSeconds
		&& MaxGustChangeSeconds <= MinGustIntervalSeconds
		&& FMath::IsFinite(MinSpeedAmbientVolumeScale) && FMath::IsFinite(MaxSpeedAmbientVolumeScale)
		&& MinSpeedAmbientVolumeScale >= 0.0f && MinSpeedAmbientVolumeScale <= MaxSpeedAmbientVolumeScale;
}

float FASZoneRadiationSettings::GetDamagePerTick(float Radiation) const
{
	const float ClampedRadiation = FMath::Clamp(Radiation, 0.0f, UASRadiationAttributeSet::MaxRadiation);
	// 피폭 중 100 아래로 내려가도 기본 피해는 유지한다.
	const float Damage = DamagePerTick * FMath::Max(1.0f, ClampedRadiation / UASRadiationAttributeSet::ExposureRadiation);
	return FMath::RoundToFloat(Damage * 10.0f) / 10.0f;
}

const FASZoneEventSettings* UASZoneEffectDefinition::FindEvent(FName EventId) const
{
	return Events.FindByPredicate([EventId](const FASZoneEventSettings& Event)
	{
		return Event.EventId == EventId;
	});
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
			if (!Group[0]->MatchesConditions(Context))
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

bool UASZoneEffectDefinition::UsesRadiation() const
{
	if (!IsValid(ZoneEffectTable) || ZoneEffectTable->GetRowStruct() != FASZoneEffectRow::StaticStruct())
	{
		return false;
	}
	for (const auto& Pair : ZoneEffectTable->GetRowMap())
	{
		const FASZoneEffectRow* Row = reinterpret_cast<const FASZoneEffectRow*>(Pair.Value);
		if (Row && Row->DataTag == ASZoneEffectTags::RadiationGainTag)
		{
			return true;
		}
	}
	return false;
}

bool UASZoneEffectDefinition::ValidateDefinition(TArray<FString>& OutErrors, bool bIncludePresentation) const
{
	const int32 InitialErrorCount = OutErrors.Num();
	const FString AssetName = GetName();
	const auto ValidateAudioVolume = [&OutErrors](const FString& Path, const TCHAR* Field, float Volume)
	{
		if (!FMath::IsFinite(Volume) || Volume < 0.0f || Volume > 1.0f)
		{
			OutErrors.Add(FString::Printf(TEXT("%s.%s must be finite and between 0 and 1."), *Path, Field));
		}
	};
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
				if (!Row->RequiredEvent.IsNone() && !FindEvent(Row->RequiredEvent))
				{
					OutErrors.Add(FString::Printf(TEXT("%s has unknown RequiredEvent '%s'."),
						*RowPath, *Row->RequiredEvent.ToString()));
				}
				FGroupValidation& Group = Groups.FindOrAdd(FGroupKey(Row->ZoneId, Row->Target, Row->Effect));
				if (Group.FirstRow && (Group.FirstRow->Phase != Row->Phase
					|| Group.FirstRow->RequiredEvent != Row->RequiredEvent))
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
	if (UsesRadiation())
	{
		const FString RadiationPath = AssetName + TEXT(": Radiation");
		const UGameplayEffect* Damage = Radiation.DamageEffect.GetDefaultObject();
		if (!Damage)
		{
			OutErrors.Add(RadiationPath + TEXT(".DamageEffect must be set."));
		}
		else
		{
			const float Period = Damage->Period.GetValueAtLevel(1.0f);
			if (Damage->DurationPolicy != EGameplayEffectDurationType::Infinite || !FMath::IsFinite(Period) || Period <= 0.0f)
			{
				OutErrors.Add(RadiationPath + TEXT(".DamageEffect must have Infinite duration and a positive period."));
			}
			if (Damage->GetStackingType() != EGameplayEffectStackingType::None)
			{
				OutErrors.Add(RadiationPath + TEXT(".DamageEffect must have no stacking (StackingType must be None)."));
			}
			TSet<FGameplayTag> RequiredTags;
			TSet<FName> RequiredNames;
			for (const FGameplayModifierInfo& Modifier : Damage->Modifiers)
			{
				ASZoneEffectDefinitionPrivate::CollectSetByCaller(Modifier.ModifierMagnitude, RequiredTags, RequiredNames);
			}
			if (!RequiredTags.Contains(ASZoneEffectTags::RadiationDamageTag))
			{
				OutErrors.Add(RadiationPath + TEXT(".DamageEffect must read SetByCaller 'Data.Zone.RadiationDamage'."));
			}
		}
		if (!FMath::IsFinite(Radiation.DecayPerSecond) || Radiation.DecayPerSecond < 0.0f)
		{
			OutErrors.Add(RadiationPath + TEXT(".DecayPerSecond must be finite and greater than or equal to 0."));
		}
		if (!FMath::IsFinite(Radiation.DamagePerTick) || Radiation.DamagePerTick <= 0.0f)
		{
			OutErrors.Add(RadiationPath + TEXT(".DamagePerTick must be finite and greater than 0."));
		}
	}
	const bool bValidUpdateInterval = FMath::IsFinite(UpdateInterval) && UpdateInterval > 0.0f;
	if (!bValidUpdateInterval)
	{
		OutErrors.Add(AssetName + TEXT(": UpdateInterval must be finite and greater than 0."));
	}
	const auto IsValidFogValue = [](float Value)
	{
		return FMath::IsFinite(Value) && Value >= 0.0f && Value <= 1.0f;
	};
	TSet<FName> EventIds;
	for (const FASZoneEventSettings& Event : Events)
	{
		const FString EventPath = FString::Printf(TEXT("%s: Events[%s]"), *AssetName, *Event.EventId.ToString());
		if (Event.EventId.IsNone())
		{
			OutErrors.Add(EventPath + TEXT(".EventId must not be None."));
		}
		else if (EventIds.Contains(Event.EventId))
		{
			OutErrors.Add(EventPath + TEXT(" has a duplicate EventId."));
		}
		EventIds.Add(Event.EventId);

		const auto ValidateEventTime = [&OutErrors, &EventPath](const TCHAR* Field, float Value)
		{
			if (!FMath::IsFinite(Value) || Value <= 0.0f)
			{
				OutErrors.Add(FString::Printf(TEXT("%s.%s must be finite and greater than 0."), *EventPath, Field));
			}
		};
		const FASZoneStrikeSettings& Strike = Event.Strike;
		if (Strike.bEnabled)
		{
			ValidateEventTime(TEXT("Strike.MarkIntervalSeconds"), Strike.MarkIntervalSeconds);
			if (!FMath::IsFinite(Strike.MarkIntervalStepSeconds) || Strike.MarkIntervalStepSeconds < 0.0f)
			{
				OutErrors.Add(EventPath + TEXT(".Strike.MarkIntervalStepSeconds must be finite and non-negative."));
			}
			ValidateEventTime(TEXT("Strike.MinMarkIntervalSeconds"), Strike.MinMarkIntervalSeconds);
			ValidateEventTime(TEXT("Strike.StrikeDelaySeconds"), Strike.StrikeDelaySeconds);
			ValidateEventTime(TEXT("Strike.StrikeRadius"), Strike.StrikeRadius);
			for (int32 Level = ASMap::MinDangerLevel; Level <= ASMap::MaxDangerLevel; ++Level)
			{
				const float Damage = Strike.GetDamageForLevel(Level);
				if (!FMath::IsFinite(Damage) || Damage < 0.0f)
				{
					OutErrors.Add(FString::Printf(TEXT("%s.Strike.Level%d must be finite and non-negative."), *EventPath, Level));
				}
			}
			if (!Strike.DamageEffect)
			{
				OutErrors.Add(EventPath + TEXT(".Strike.DamageEffect must be set."));
			}
			if (!Strike.MarkerClass)
			{
				OutErrors.Add(EventPath + TEXT(".Strike.MarkerClass must be set."));
			}
			if (bIncludePresentation)
			{
				ValidateEventTime(TEXT("Strike.StrikeVFXScale"), Strike.StrikeVFXScale);
			}
		}
		ValidateEventTime(TEXT("DurationSeconds"), Event.DurationSeconds);
		ValidateEventTime(TEXT("WarningSeconds"), Event.WarningSeconds);
		if (bValidUpdateInterval && FMath::IsFinite(Event.DurationSeconds) && Event.DurationSeconds > 0.0f
			&& Event.DurationSeconds < UpdateInterval)
		{
			OutErrors.Add(EventPath + TEXT(".DurationSeconds must be greater than or equal to UpdateInterval."));
		}
		if (bIncludePresentation)
		{
			if (Event.Wind.bEnabled && !Event.Wind.IsValid())
			{
				OutErrors.Add(EventPath + TEXT(".Wind requires finite, ordered speed, gust interval, gust change, and ambient volume ranges, with MaxGustChangeSeconds no longer than MinGustIntervalSeconds."));
			}
			const FASZoneEventAudioSettings& Audio = Event.Audio;
			ValidateAudioVolume(EventPath, TEXT("Audio.AmbientVolume"), Audio.AmbientVolume);
			ValidateAudioVolume(EventPath, TEXT("Audio.ExtraAmbientVolume"), Audio.ExtraAmbientVolume);
			ValidateAudioVolume(EventPath, TEXT("Audio.StartVolume"), Audio.StartVolume);
			ValidateAudioVolume(EventPath, TEXT("Audio.WarningVolume"), Audio.WarningVolume);
			ValidateAudioVolume(EventPath, TEXT("Strike.StrikeVolume"), Strike.StrikeVolume);
			ValidateAudioVolume(EventPath, TEXT("Strike.PlayerHitVolume"), Strike.PlayerHitVolume);
			for (const float StartSeconds : Strike.StrikeSoundStartSeconds)
			{
				if (!FMath::IsFinite(StartSeconds) || StartSeconds < 0.0f)
				{
					OutErrors.Add(EventPath + TEXT(".Strike.StrikeSoundStartSeconds must be finite and non-negative."));
					break;
				}
			}
			for (const float FadeSeconds : {Audio.FadeInSeconds, Audio.FadeOutSeconds})
			{
				if (!FMath::IsFinite(FadeSeconds) || FadeSeconds < 0.0f)
				{
					OutErrors.Add(EventPath + TEXT(".Audio fade times must be finite and non-negative."));
					break;
				}
			}
			if (!FMath::IsFinite(Event.MapPatternTileSize) || Event.MapPatternTileSize <= 0.0f)
			{
				OutErrors.Add(EventPath + TEXT(".MapPatternTileSize must be finite and greater than 0."));
			}
			if (!FMath::IsFinite(Event.MapPatternPulseAmplitude)
				|| Event.MapPatternPulseAmplitude < 0.0f || Event.MapPatternPulseAmplitude > 0.35f)
			{
				OutErrors.Add(EventPath + TEXT(".MapPatternPulseAmplitude must be finite and between 0 and 0.35."));
			}
			if (!FMath::IsFinite(Event.MapPatternFlickerAmount)
				|| Event.MapPatternFlickerAmount < 0.0f || Event.MapPatternFlickerAmount > 1.0f)
			{
				OutErrors.Add(EventPath + TEXT(".MapPatternFlickerAmount must be finite and between 0 and 1."));
			}
			if (!FMath::IsFinite(Event.MapPatternColor.R) || !FMath::IsFinite(Event.MapPatternColor.G)
				|| !FMath::IsFinite(Event.MapPatternColor.B) || !FMath::IsFinite(Event.MapPatternColor.A))
			{
				OutErrors.Add(EventPath + TEXT(".MapPatternColor channels must be finite."));
			}
			if (!IsValidFogValue(Event.FogAlpha))
			{
				OutErrors.Add(EventPath + TEXT(".FogAlpha must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.FogColor.R) || !IsValidFogValue(Event.FogColor.G)
				|| !IsValidFogValue(Event.FogColor.B) || !IsValidFogValue(Event.FogColor.A))
			{
				OutErrors.Add(EventPath + TEXT(".FogColor channels must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.FogHaze))
			{
				OutErrors.Add(EventPath + TEXT(".FogHaze must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenDarkness))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenDarkness must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenVignette))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenVignette must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenNightScale))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenNightScale must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenRain))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenRain must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenDust))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenDust must be finite and between 0 and 1."));
			}
			if (!IsValidFogValue(Event.ScreenGlitch))
			{
				OutErrors.Add(EventPath + TEXT(".ScreenGlitch must be finite and between 0 and 1."));
			}
		}
	}
	return OutErrors.Num() == InitialErrorCount;
}

#if WITH_EDITOR
EDataValidationResult UASZoneEffectDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	TArray<FString> Errors;
	if (!ValidateDefinition(Errors))
	{
		for (const FString& Error : Errors)
		{
			Context.AddError(FText::FromString(Error));
		}
		return EDataValidationResult::Invalid;
	}
	return SuperResult == EDataValidationResult::Invalid ? SuperResult : EDataValidationResult::Valid;
}
#endif

#undef LOCTEXT_NAMESPACE
