#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Modules/Data/ASModuleBalanceRows.h"
#include "ASModuleSettings.generated.h"

struct FASResolvedModuleOption
{
	FName OptionId;
	FASModuleOptionBalanceRow Data;
};

/** Retired catalogue IDs remain readable in saves and authored rewards. */
USTRUCT(BlueprintType)
struct FASModuleIdRedirect
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName OldId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName NewId;
};

/** Two equipment tables, lobby slot count, and reward generation rules. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Modules"))
class APOCALYPSESURVIVAL_API UASModuleSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Loadout", meta = (ClampMin = "1", UIMin = "1"))
	int32 SlotCount = 3;

	UPROPERTY(Config, EditAnywhere, Category = "Data", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASModuleBalanceRow"))
	TSoftObjectPtr<UDataTable> ModuleBalanceTable;

	UPROPERTY(Config, EditAnywhere, Category = "Data", meta = (RequiredAssetDataTags = "RowStructure=/Script/ApocalypseSurvival.ASModuleOptionBalanceRow"))
	TSoftObjectPtr<UDataTable> OptionBalanceTable;

	/** Increment when saved option ranges or units must be brought up to date. */
	UPROPERTY(Config, EditAnywhere, Category = "Balance", meta = (ClampMin = "1"))
	int32 OptionBalanceVersion = 1;

	UPROPERTY(Config, EditAnywhere, Category = "Data")
	TArray<FASModuleIdRedirect> ModuleIdRedirects;

	/** Removed option row IDs mapped directly to their current definitions. */
	UPROPERTY(Config, EditAnywhere, Category = "Data")
	TMap<FName, FName> OptionIdRedirects;

	/** Retired definitions are excluded from acquisition/equipment; old owned records remain in saves. */
	UPROPERTY(Config, EditAnywhere, Category = "Data")
	TArray<FName> RetiredModuleIds;

	/** Per-option fraction of an unmodified stat, including legacy flat rolls. */
	UPROPERTY(Config, EditAnywhere, Category = "Balance", meta = (ClampMin = "0", ClampMax = "0.1"))
	float MaxOptionRatio = 0.02f;

	UPROPERTY(Config, EditAnywhere, Category = "Save")
	FString SaveSlotPrefix = TEXT("ModuleProgression");

	/** Weights for 0, 1, 2, and 3 options. */
	UPROPERTY(Config, EditAnywhere, Category = "Options", meta = (ClampMin = "0.0"))
	TArray<float> OptionCountWeights;

	int32 GetSlotCount() const { return FMath::Max(1, SlotCount); }
	/** Unknown IDs are preserved; invalid/cyclic redirects return None. */
	UFUNCTION(BlueprintPure, Category = "Modules")
	FName ResolveModuleId(FName ModuleId) const;
	bool IsModuleRetired(FName ModuleId) const { return RetiredModuleIds.Contains(ResolveModuleId(ModuleId)); }
	const FASModuleBalanceRow* FindModule(FName ModuleId, FString& OutError) const;
	const FASModuleOptionBalanceRow* FindOption(FName OptionId, FString& OutError) const;
	bool ResolveOptionPool(FName ModuleId, TArray<FASResolvedModuleOption>& OutPool, FString& OutError) const;
	bool ValidateConfiguration(FString& OutError) const;
	/** Shared preflight for editor/configuration validation and weighted reward generation. */
	bool ValidateOptionCountWeights(int32 AvailableOptionCount, double& OutTotal, FString& OutError) const;
	bool ResolveInstanceLoadout(const TArray<FASModuleInstanceData>& Instances, FString& OutError) const;
	bool GenerateInstance(FName ModuleId, int32 OptionCount, FRandomStream& Random, FASModuleInstanceData& OutInstance, FString& OutError) const;
	bool GenerateInstanceFromConfiguredWeights(FName ModuleId, FRandomStream& Random, FASModuleInstanceData& OutInstance, FString& OutError) const;

	/** Validates saved fields and resolves legacy stats. Drop ranges and probabilities apply only to new rolls. */
	bool ResolveOptionStat(const FASModuleOptionRoll& Roll, EASModuleStat& OutStat, FString& OutError) const;
	bool ResolveOptionBalanceRule(const FASModuleOptionRoll& Roll, FASResolvedModuleOption& OutRule, FString& OutError) const;

private:
	const FASModuleOptionBalanceRow* FindOptionDefinition(FName OptionId, FString& OutError) const;
};
