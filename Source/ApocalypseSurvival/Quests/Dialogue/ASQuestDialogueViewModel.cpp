#include "Quests/Dialogue/ASQuestDialogueViewModel.h"
void UASQuestDialogueViewModel::SetLine(const FText& InSpeaker,const FText& InLine,const FText& InContinue)
{
 UE_MVVM_SET_PROPERTY_VALUE(Speaker,InSpeaker);
 UE_MVVM_SET_PROPERTY_VALUE(Line,InLine);
 UE_MVVM_SET_PROPERTY_VALUE(ContinueLabel,InContinue);
}
