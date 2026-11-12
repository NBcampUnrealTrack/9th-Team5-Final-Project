#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"
void UASQuestEntryViewModel::SetEntry(const FASQuestJournalEntryPresentation& Entry)
{
 if (Presentation==Entry) return;
 Presentation=Entry;
 TArray<FText> Goals,Items;
 for (const auto& Goal:Entry.Goals)
  Goals.Add(FText::Format(NSLOCTEXT("QuestUI","GoalLine","{0}  {1}  {2}"),Goal.Label,Goal.Count,
   Goal.bComplete?NSLOCTEXT("QuestUI","GoalDone","완료"):FText::GetEmpty()));
 for (const auto& Item:Entry.Items)
  Items.Add(FText::Format(NSLOCTEXT("QuestUI","ItemLine","{0}\n{1}"),Item.Name,Item.Acquisition));
 GoalsText=Entry.bReported?NSLOCTEXT("QuestUI","HandedIn","의뢰인에게 보고하고 물품을 전달했습니다."):FText::Join(FText::FromString(TEXT("\n\n")),Goals);
 ItemsText=Items.IsEmpty()?NSLOCTEXT("QuestUI","NoItems","필요한 물품 없음"):FText::Join(FText::FromString(TEXT("\n\n")),Items);
 UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(Presentation);
 UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(GoalsText);
 UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(ItemsText);
}
