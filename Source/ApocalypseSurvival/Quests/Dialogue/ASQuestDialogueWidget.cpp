#include "Quests/Dialogue/ASQuestDialogueWidget.h"
#include "Quests/Dialogue/ASQuestDialogueViewModel.h"
#include "Quests/Dialogue/ASQuestDialogueComponent.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Components/Button.h"
void UASQuestDialogueWidget::NativeConstruct()
{
 Super::NativeConstruct();
 if(!ViewModel) ViewModel=NewObject<UASQuestDialogueViewModel>(this);
 ASItemViewBinding::Set(this,TEXT("QuestDialogueVM"),ViewModel);
 if(ContinueButton) ContinueButton->OnClicked.AddUniqueDynamic(this,&ThisClass::Continue);
 if(CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this,&ThisClass::Close);
}
void UASQuestDialogueWidget::NativeDestruct()
{
 if(ContinueButton) ContinueButton->OnClicked.RemoveDynamic(this,&ThisClass::Continue);
 if(CloseButton) CloseButton->OnClicked.RemoveDynamic(this,&ThisClass::Close);
 Super::NativeDestruct();
}
void UASQuestDialogueWidget::ShowLine(UASQuestDialogueComponent* InDialogue,const FText& Speaker,const FText& Line,const FText& ContinueLabel)
{
 Dialogue=InDialogue;
 if(!ViewModel) ViewModel=NewObject<UASQuestDialogueViewModel>(this);
 ViewModel->SetLine(Speaker,Line,ContinueLabel);
 ASItemViewBinding::Set(this,TEXT("QuestDialogueVM"),ViewModel);
}
void UASQuestDialogueWidget::Continue(){if(Dialogue.IsValid()) Dialogue->ServerAdvanceDialogue();}
void UASQuestDialogueWidget::Close(){if(Dialogue.IsValid()) Dialogue->ServerCloseDialogue();}
