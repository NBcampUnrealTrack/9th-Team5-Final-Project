#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "ASQuestDialogueViewModel.generated.h"
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASQuestDialogueViewModel : public UMVVMViewModelBase
{
 GENERATED_BODY()
public:
 void SetLine(const FText& InSpeaker,const FText& InLine,const FText& InContinue);
 UPROPERTY(BlueprintReadOnly,FieldNotify) FText Speaker;
 UPROPERTY(BlueprintReadOnly,FieldNotify) FText Line;
 UPROPERTY(BlueprintReadOnly,FieldNotify) FText ContinueLabel;
};
