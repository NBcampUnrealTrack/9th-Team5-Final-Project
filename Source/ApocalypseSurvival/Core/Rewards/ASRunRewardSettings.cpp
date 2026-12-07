#include "Core/Rewards/ASRunRewardSettings.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Quests/ASQuestComponent.h"

namespace
{
int32 GetMaxUnlockedModuleTier(const UASQuestComponent* Quests)
{
	if (!Quests || !Quests->IsPersistenceReady()) return 1;

	for (int32 Tier = 4; Tier >= 2; --Tier)
	{
		FASQuestProgress Progress;
		if (Quests->GetQuestProgress(UASRunRewardSettings::GetModuleTierUnlockQuest(Tier), Progress)
			&& Progress.Status == EASQuestStatus::RewardClaimed)
		{
			return Tier;
		}
	}
	return 1;
}
}

FName UASRunRewardSettings::GetModuleTierUnlockQuest(int32 Tier)
{
	switch (Tier)
	{
	case 2: return TEXT("Main.Chapter01");
	case 3: return TEXT("Main.Chapter03");
	case 4: return TEXT("Main.Chapter04");
	default: return NAME_None;
	}
}

int32 UASRunRewardSettings::GetKillScore(EASMonsterRewardTier Tier) const
{
	return FMath::Max(0, MonsterScores.FindRef(Tier));
}

int32 UASRunRewardSettings::GetRewardCount(int64 Score) const
{
	int32 Count = 0;
	int64 BestThreshold = -1;
	for (const auto& Entry : Thresholds)
		if (Entry.MinimumScore >= 0 && Entry.MinimumScore <= Score && Entry.MinimumScore > BestThreshold)
		{
			BestThreshold = Entry.MinimumScore;
			Count = Entry.ModuleCount;
		}
	return FMath::Clamp(Count, 0, 6);
}

bool UASRunRewardSettings::ValidateRules(FString& Error) const
{
	Error.Reset();
	if (GetKillScore(EASMonsterRewardTier::Normal) <= 0
		|| GetKillScore(EASMonsterRewardTier::Elite) <= GetKillScore(EASMonsterRewardTier::Normal)
		|| GetKillScore(EASMonsterRewardTier::Boss) <= GetKillScore(EASMonsterRewardTier::Elite))
	{ Error = TEXT("Configure positive normal < elite < boss kill scores in Run Rewards."); return false; }
	TArray<FASRunRewardThreshold> Sorted = Thresholds;
	Sorted.Sort([](const auto& A, const auto& B) { return A.MinimumScore < B.MinimumScore; });
	if (Sorted.IsEmpty() || Sorted[0].MinimumScore != 0 || Sorted[0].ModuleCount != 0 || Sorted.Last().ModuleCount != 6)
	{ Error = TEXT("Reward thresholds must start at score 0 / 0 modules and reach 6 modules."); return false; }
	for (int32 Index = 0; Index < Sorted.Num(); ++Index)
		if (Sorted[Index].MinimumScore < 0 || Sorted[Index].ModuleCount < 0 || Sorted[Index].ModuleCount > 6
			|| (Index && (Sorted[Index].MinimumScore == Sorted[Index-1].MinimumScore || Sorted[Index].ModuleCount < Sorted[Index-1].ModuleCount)))
		{ Error = TEXT("Reward thresholds must be unique and module counts must increase from 0 to 6."); return false; }
	return true;
}

bool UASRunRewardSettings::RollModules(int64 Score, const UASQuestComponent* Quests,
	const TArray<FName>& PersonalUnlocked, FRandomStream& Random, TArray<FASModuleInstanceData>& OutModules, FString& Error) const
{
	OutModules.Reset();
	if (!ValidateRules(Error)) return false;
	const int32 RewardCount = GetRewardCount(Score);
	if (RewardCount == 0) return true;

	const auto* Settings = GetDefault<UASModuleSettings>();
	const UDataTable* Table = Settings->ModuleBalanceTable.LoadSynchronous();
	if (!Table || Table->GetRowStruct() != FASModuleBalanceRow::StaticStruct())
	{ Error = TEXT("Configure the module balance table before rolling run rewards."); return false; }
	const int32 MaxTier = GetMaxUnlockedModuleTier(Quests);
	TArray<FName> Pool;
	TArray<FName> Candidates = bUnlockedModulesOnly ? PersonalUnlocked : Table->GetRowNames();
	Candidates.Sort(FNameLexicalLess());
	for (FName Id : Candidates)
	{
		FString LookupError;
		const FASModuleBalanceRow* Module = Settings->FindModule(Id, LookupError);
		if (!Module || Module->PerformanceTier > MaxTier) continue;

		TArray<FASResolvedModuleOption> Options;
		double TotalWeight = 0.;
		if (Settings->ResolveOptionPool(Id, Options, LookupError)
			&& Settings->ValidateOptionCountWeights(Options.Num(), TotalWeight, LookupError))
			Pool.AddUnique(Settings->ResolveModuleId(Id));
	}
	if (Pool.IsEmpty()) { Error = TEXT("No active module with valid option weights is available for this player."); return false; }
	TArray<FASModuleInstanceData> Rolled;
	for (int32 Index = 0; Index < RewardCount; ++Index)
	{
		FASModuleInstanceData Instance;
		if (!Settings->GenerateInstanceFromConfiguredWeights(Pool[Random.RandRange(0, Pool.Num()-1)], Random, Instance, Error)) return false;
		Rolled.Add(MoveTemp(Instance));
	}
	OutModules = MoveTemp(Rolled);
	return true;
}
