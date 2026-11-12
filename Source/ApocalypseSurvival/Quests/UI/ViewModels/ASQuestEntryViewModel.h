#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Quests/UI/ViewModels/ASQuestInventoryViewModel.h"
#include "ASQuestEntryViewModel.generated.h"
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASQuestEntryViewModel : public UMVVMViewModelBase
{
 GENERATED_BODY()
public:
 void SetEntry(const FASQuestJournalEntryPresentation& Entry);
 UPROPERTY(BlueprintReadOnly,FieldNotify) FASQuestJournalEntryPresentation Presentation;
 UPROPERTY(BlueprintReadOnly,FieldNotify) FText GoalsText;
 UPROPERTY(BlueprintReadOnly,FieldNotify) FText ItemsText;
};
