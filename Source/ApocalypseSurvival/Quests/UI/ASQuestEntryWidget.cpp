#include "Quests/UI/ASQuestEntryWidget.h"
#include "Quests/UI/ViewModels/ASQuestEntryViewModel.h"
#include "Items/UI/ASItemViewBinding.h"
void UASQuestEntryWidget::SetViewModel(UASQuestEntryViewModel* Model)
{ ViewModel=Model; ASItemViewBinding::Set(this,TEXT("QuestEntryVM"),Model); }
void UASQuestEntryWidget::NativeConstruct()
{ Super::NativeConstruct(); ASItemViewBinding::Set(this,TEXT("QuestEntryVM"),ViewModel); }
