#include "Modules/Data/ASModuleSettings.h"

namespace
{
template <typename T>
const T* FindEquipmentRow(const TSoftObjectPtr<UDataTable>& Reference, FName Id, FString& OutError)
{
	OutError.Reset();
	const UDataTable* Table = Reference.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != T::StaticStruct())
	{
		OutError = FString::Printf(TEXT("Configure a data table using %s in Project Settings > Modules."), *T::StaticStruct()->GetName());
		return nullptr;
	}
	const T* Row = Id.IsNone() ? nullptr : Table->FindRow<T>(Id, TEXT("Modules"), false);
	if (!Row) OutError = FString::Printf(TEXT("Missing equipment row: %s"), *Id.ToString());
	return Row;
}
}

const FASModuleBalanceRow* UASModuleSettings::FindModule(FName ModuleId, FString& OutError) const
{
	const FName Resolved = ResolveModuleId(ModuleId);
	if (IsModuleRetired(ModuleId))
	{
		OutError = FString::Printf(TEXT("This module has been retired: %s"), *ModuleId.ToString());
		return nullptr;
	}
	if (!ModuleId.IsNone() && Resolved.IsNone())
	{
		OutError = FString::Printf(TEXT("Invalid or cyclic module ID redirect: %s"), *ModuleId.ToString());
		return nullptr;
	}
	const FASModuleBalanceRow* Row = FindEquipmentRow<FASModuleBalanceRow>(ModuleBalanceTable, Resolved, OutError);
	return Row && Row->Validate(OutError) ? Row : nullptr;
}

FName UASModuleSettings::ResolveModuleId(FName ModuleId) const
{
	for (int32 Step = 0; Step <= ModuleIdRedirects.Num(); ++Step)
	{
		const FASModuleIdRedirect* Redirect = ModuleIdRedirects.FindByPredicate(
			[ModuleId](const FASModuleIdRedirect& Entry) { return Entry.OldId == ModuleId; });
		if (!Redirect) return ModuleId;
		if (ModuleId.IsNone() || Redirect->NewId.IsNone()) return NAME_None;
		ModuleId = Redirect->NewId;
	}
	return NAME_None;
}

const FASModuleOptionBalanceRow* UASModuleSettings::FindOption(FName OptionId, FString& OutError) const
{
	const FASModuleOptionBalanceRow* Row = FindOptionDefinition(OptionId, OutError);
	return Row && Row->Validate(OutError) ? Row : nullptr;
}

const FASModuleOptionBalanceRow* UASModuleSettings::FindOptionDefinition(FName OptionId, FString& OutError) const
{
	if (const FName* CurrentId = OptionIdRedirects.Find(OptionId)) OptionId = *CurrentId;
	return FindEquipmentRow<FASModuleOptionBalanceRow>(OptionBalanceTable, OptionId, OutError);
}

bool UASModuleSettings::ResolveOptionStat(const FASModuleOptionRoll& Roll, EASModuleStat& OutStat, FString& OutError) const
{
	OutError.Reset();
	OutStat = Roll.Stat;
	if (Roll.OptionId.IsNone() || !FMath::IsFinite(Roll.Value))
	{
		OutError = TEXT("The saved option ID or value is invalid.");
		return false;
	}
	if (static_cast<uint8>(Roll.ValueMode) > static_cast<uint8>(EASModuleValueMode::PercentOfBase))
	{
		OutError = TEXT("The saved option value mode is invalid.");
		return false;
	}
	if (OutStat == EASModuleStat::None)
	{
		// Old profiles only need the stat mapping, even if a new drop rule is temporarily invalid.
		const FASModuleOptionBalanceRow* Option = FindOptionDefinition(Roll.OptionId, OutError);
		if (!Option) return false;
		OutStat = Option->Stat;
	}
	if (OutStat == EASModuleStat::None || static_cast<uint8>(OutStat) > static_cast<uint8>(EASModuleStat::DamageReduction))
	{
		OutError = TEXT("The saved option stat is invalid.");
		return false;
	}
	return true;
}

bool UASModuleSettings::ResolveOptionBalanceRule(const FASModuleOptionRoll& Roll, FASResolvedModuleOption& OutRule,
	FString& OutError) const
{
	EASModuleStat Stat;
	if (!ResolveOptionStat(Roll, Stat, OutError)) return false;
	const FName* Redirect = OptionIdRedirects.Find(Roll.OptionId);
	const FName CurrentId = Redirect ? *Redirect : Roll.OptionId;
	const UDataTable* Table = OptionBalanceTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FASModuleOptionBalanceRow::StaticStruct())
	{
		OutError = TEXT("Configure the module option table before upgrading the profile.");
		return false;
	}
	const FASModuleOptionBalanceRow* Rule = Table->FindRow<FASModuleOptionBalanceRow>(CurrentId, TEXT("Option balance upgrade"), false);
	FName RuleId = CurrentId;
	if (!Rule || Rule->Stat != Stat)
	{
		Rule = nullptr;
		for (const auto& Entry : Table->GetRowMap())
		{
			const auto* Candidate = reinterpret_cast<const FASModuleOptionBalanceRow*>(Entry.Value);
			if (Candidate->Stat != Stat || Candidate->Weight <= 0.0f) continue;
			if (Rule)
			{
				OutError = FString::Printf(TEXT("Saved option %s matches more than one current balance rule."), *Roll.OptionId.ToString());
				return false;
			}
			Rule = Candidate;
			RuleId = Entry.Key;
		}
	}
	if (!Rule)
	{
		OutError = FString::Printf(TEXT("Saved option %s has no current balance rule."), *Roll.OptionId.ToString());
		return false;
	}
	if (!Rule->Validate(OutError)) return false;
	OutRule = {RuleId, *Rule};
	return true;
}

bool UASModuleSettings::ResolveOptionPool(FName ModuleId, TArray<FASResolvedModuleOption>& OutPool, FString& OutError) const
{
	OutPool.Reset();
	const FASModuleBalanceRow* Module = FindModule(ModuleId, OutError);
	if (!Module) return false;
	if (Module->OptionPoolId.IsNone()) return true;
	const UDataTable* Table = OptionBalanceTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FASModuleOptionBalanceRow::StaticStruct())
	{
		OutError = TEXT("Configure the module option table using ASModuleOptionBalanceRow.");
		return false;
	}
	bool bPoolExists = false;
	for (const auto& Pair : Table->GetRowMap())
	{
		const FASModuleOptionBalanceRow& Option = *reinterpret_cast<const FASModuleOptionBalanceRow*>(Pair.Value);
		if (Option.PoolId != Module->OptionPoolId) continue;
		bPoolExists = true;
		if (!Option.Validate(OutError)) { OutPool.Reset(); return false; }
		if (Option.Weight > 0.0f) OutPool.Add({Pair.Key, Option});
	}
	if (!bPoolExists)
	{
		OutError = FString::Printf(TEXT("Module %s references a missing option pool: %s"), *ModuleId.ToString(), *Module->OptionPoolId.ToString());
		return false;
	}
	// Reimports may change DataTable map order; seeded rolls remain reproducible.
	OutPool.Sort([](const FASResolvedModuleOption& A, const FASResolvedModuleOption& B) { return A.OptionId.LexicalLess(B.OptionId); });
	return true;
}

bool UASModuleSettings::ValidateConfiguration(FString& OutError) const
{
	OutError.Reset();
	if (OptionBalanceVersion < 1) { OutError = TEXT("Set a positive module option balance version."); return false; }
	double Total = 0.0;
	if (!ValidateOptionCountWeights(1, Total, OutError)) return false;
	if (!FMath::IsFinite(MaxOptionRatio) || MaxOptionRatio < 0.0f || MaxOptionRatio > 0.1f)
	{
		OutError = TEXT("Module option ratio cap must be between zero and 0.1.");
		return false;
	}
	const UDataTable* Modules = ModuleBalanceTable.LoadSynchronous();
	const UDataTable* Options = OptionBalanceTable.LoadSynchronous();
	if (!Modules || Modules->GetRowStruct() != FASModuleBalanceRow::StaticStruct()
		|| !Options || Options->GetRowStruct() != FASModuleOptionBalanceRow::StaticStruct())
	{
		OutError = TEXT("Configure the module and option tables in Project Settings > Modules.");
		return false;
	}
	for (const auto& Pair : Options->GetRowMap()) if (!FindOption(Pair.Key, OutError)) return false;
	for (const auto& Redirect : OptionIdRedirects)
	{
		if (Redirect.Key.IsNone() || Options->GetRowMap().Contains(Redirect.Key) || !Options->GetRowMap().Contains(Redirect.Value))
		{
			OutError = FString::Printf(TEXT("Option redirect %s must map a removed ID directly to an active row."), *Redirect.Key.ToString());
			return false;
		}
	}
	for (FName Retired : RetiredModuleIds)
	{
		if (Retired.IsNone() || Modules->GetRowMap().Contains(Retired))
		{
			OutError = TEXT("Retired module IDs must be non-empty and absent from the active table.");
			return false;
		}
	}
	TSet<FName> RedirectSources;
	for (const FASModuleIdRedirect& Redirect : ModuleIdRedirects)
	{
		if (Redirect.OldId.IsNone() || Redirect.NewId.IsNone() || RedirectSources.Contains(Redirect.OldId)
			|| Modules->GetRowMap().Contains(Redirect.OldId) || !FindModule(Redirect.OldId, OutError))
		{
			OutError = FString::Printf(TEXT("Module redirect %s must have one source, a valid destination, and no active source row. %s"),
				*Redirect.OldId.ToString(), *OutError);
			return false;
		}
		RedirectSources.Add(Redirect.OldId);
	}
	TMap<TPair<FName, int32>, FName> CoreOwners;
	for (const auto& Pair : Modules->GetRowMap())
	{
		TArray<FASResolvedModuleOption> Pool;
		if (!ResolveOptionPool(Pair.Key, Pool, OutError)) return false;
		const FASModuleBalanceRow* Module = FindModule(Pair.Key, OutError);
		const TPair<FName, int32> CoreAndTier(Module->GetCoreEffectIdentity(), Module->PerformanceTier);
		if (const FName* Existing = CoreOwners.Find(CoreAndTier))
		{
			OutError = FString::Printf(TEXT("Modules %s and %s share core effect %s in tier %d. Keep one row per tier."),
				*Existing->ToString(), *Pair.Key.ToString(), *CoreAndTier.Key.ToString(), CoreAndTier.Value);
			return false;
		}
		CoreOwners.Add(CoreAndTier, Pair.Key);
		if (!ValidateOptionCountWeights(Pool.Num(), Total, OutError))
		{
			OutError = FString::Printf(TEXT("Module %s: %s"), *Pair.Key.ToString(), *OutError);
			return false;
		}
	}
	return true;
}

bool UASModuleSettings::ValidateOptionCountWeights(int32 AvailableOptionCount, double& OutTotal, FString& OutError) const
{
	OutError.Reset();
	OutTotal = 0.0;
	if (OptionCountWeights.Num() != 4) { OutError = TEXT("Configure four option-count weights (for 0, 1, 2, and 3)."); return false; }
	for (int32 Index = 0; Index < OptionCountWeights.Num(); ++Index)
	{
		const float Weight = OptionCountWeights[Index];
		if (!FMath::IsFinite(Weight) || Weight < 0.0f) { OutError = TEXT("Option-count weights must be finite and non-negative."); return false; }
		if (Weight > 0.0f && Index > 0 && AvailableOptionCount == 0)
		{
			OutError = TEXT("Positive option counts require at least one enabled option in the module pool.");
			return false;
		}
		OutTotal += Weight;
	}
	if (OutTotal <= 0.0) { OutError = TEXT("At least one option-count weight must be positive."); return false; }
	return true;
}

bool UASModuleSettings::ResolveInstanceLoadout(const TArray<FASModuleInstanceData>& Instances, FString& OutError) const
{
	OutError.Reset();
	if (Instances.Num() > GetSlotCount()) { OutError = TEXT("The module loadout exceeds the slot limit."); return false; }
	TSet<FGuid> SeenInstances;
	TSet<FName> SeenCoreEffects;
	for (const FASModuleInstanceData& Instance : Instances)
	{
		if (Instance.IsEmpty()) continue;
		if (!Instance.InstanceId.IsValid() || Instance.ModuleId.IsNone() || Instance.Options.Num() > 3)
		{
			OutError = TEXT("Module instance identity or option count is invalid.");
			return false;
		}
		const FASModuleBalanceRow* Module = FindModule(Instance.ModuleId, OutError);
		if (!Module) return false;
		const FName CoreId = Module->GetCoreEffectIdentity();
		if (SeenInstances.Contains(Instance.InstanceId) || SeenCoreEffects.Contains(CoreId))
		{
			OutError = TEXT("The same module instance or core effect cannot occupy multiple slots.");
			return false;
		}
		for (const FASModuleOptionRoll& Roll : Instance.Options)
		{
			EASModuleStat Stat;
			if (!ResolveOptionStat(Roll, Stat, OutError)) return false;
		}
		SeenInstances.Add(Instance.InstanceId);
		SeenCoreEffects.Add(CoreId);
	}
	return true;
}

bool UASModuleSettings::GenerateInstance(FName ModuleId, int32 OptionCount, FRandomStream& Random, FASModuleInstanceData& OutInstance, FString& OutError) const
{
	OutInstance = FASModuleInstanceData(); OutError.Reset();
	if (OptionCount < 0 || OptionCount > 3) { OutError = TEXT("Option count must be between zero and three."); return false; }
	TArray<FASResolvedModuleOption> Available;
	if (!ResolveOptionPool(ModuleId, Available, OutError)) return false;
	if (OptionCount > 0 && Available.IsEmpty()) { OutError = TEXT("The module has no enabled options to roll."); return false; }
	double TotalWeight = 0.0;
	for (const FASResolvedModuleOption& Option : Available) TotalWeight += Option.Data.Weight;
	FASModuleInstanceData Result;
	Result.InstanceId = FGuid::NewGuid(); Result.ModuleId = ResolveModuleId(ModuleId);
	for (int32 Index = 0; Index < OptionCount; ++Index)
	{
		double Pick = Random.FRand() * TotalWeight;
		int32 ChosenIndex = Available.Num() - 1;
		for (int32 Candidate = 0; Candidate < Available.Num(); ++Candidate)
		{
			Pick -= Available[Candidate].Data.Weight;
			if (Pick < 0.0) { ChosenIndex = Candidate; break; }
		}
		const FASResolvedModuleOption& Chosen = Available[ChosenIndex];
		FASModuleOptionRoll& Roll = Result.Options.AddDefaulted_GetRef();
		Roll.OptionId = Chosen.OptionId;
		Roll.Stat = Chosen.Data.Stat;
		Roll.ValueMode = Chosen.Data.ValueMode;
		Roll.Value = Chosen.Data.RollValue(Random);
	}
	OutInstance = MoveTemp(Result);
	return true;
}

bool UASModuleSettings::GenerateInstanceFromConfiguredWeights(FName ModuleId, FRandomStream& Random, FASModuleInstanceData& OutInstance, FString& OutError) const
{
	OutInstance = FASModuleInstanceData(); OutError.Reset();
	TArray<FASResolvedModuleOption> Pool;
	if (!ResolveOptionPool(ModuleId, Pool, OutError)) return false;
	double Total = 0.0;
	if (!ValidateOptionCountWeights(Pool.Num(), Total, OutError)) return false;
	double Pick = Random.FRand() * Total;
	int32 ChosenCount = 0;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		if (OptionCountWeights[Index] <= 0.0f) continue;
		ChosenCount = Index;
		Pick -= OptionCountWeights[Index];
		if (Pick < 0.0) break;
	}
	return GenerateInstance(ModuleId, ChosenCount, Random, OutInstance, OutError);
}
