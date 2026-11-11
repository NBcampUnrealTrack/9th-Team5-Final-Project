#include "Quests/Persistence/ASQuestSaveData.h"

bool FASQuestSaveData::HasSameQuestStates(const FASQuestSaveData& Other) const
{
	if (DataVersion != Other.DataVersion || Quests.Num() != Other.Quests.Num()) return false;
	for (int32 Index = 0; Index < Quests.Num(); ++Index)
		if (Quests[Index].QuestId != Other.Quests[Index].QuestId || Quests[Index].Status != Other.Quests[Index].Status) return false;
	return true;
}

bool FASQuestSaveData::IsEquivalentTo(const FASQuestSaveData& Other) const
{
	if (!HasSameQuestStates(Other)) return false;
	for (int32 Index = 0; Index < Quests.Num(); ++Index)
	{
		const auto& A = Quests[Index].Objectives;
		const auto& B = Other.Quests[Index].Objectives;
		if (A.Num() != B.Num()) return false;
		for (int32 Objective = 0; Objective < A.Num(); ++Objective)
			if (A[Objective].ObjectiveId != B[Objective].ObjectiveId || A[Objective].CurrentCount != B[Objective].CurrentCount) return false;
	}
	return true;
}

bool FASQuestSaveData::Validate(FString& OutError) const
{
	OutError.Reset();
	if (DataVersion != CurrentVersion || Quests.Num() > ASQuestLimits::MaxQuests)
	{
		OutError = TEXT("Unsupported quest save version or too many saved quests (maximum 256).");
		return false;
	}
	TSet<FName> QuestIds;
	for (const FASQuestSaveRecord& Quest : Quests)
	{
		if (Quest.QuestId.IsNone() || QuestIds.Contains(Quest.QuestId) || Quest.Objectives.Num() > ASQuestLimits::MaxObjectives
			|| static_cast<uint8>(Quest.Status) > static_cast<uint8>(EASQuestStatus::RewardClaimed))
		{
			OutError = TEXT("Saved quests contain invalid IDs, duplicate IDs, statuses, or too many objectives.");
			return false;
		}
		QuestIds.Add(Quest.QuestId);
		TSet<FName> ObjectiveIds;
		for (const FASQuestObjectiveProgress& Objective : Quest.Objectives)
		{
			if (Objective.ObjectiveId.IsNone() || ObjectiveIds.Contains(Objective.ObjectiveId) || Objective.CurrentCount < 0)
			{
				OutError = TEXT("Saved objectives contain invalid IDs, duplicate IDs, or negative counts.");
				return false;
			}
			ObjectiveIds.Add(Objective.ObjectiveId);
		}
	}
	return true;
}
