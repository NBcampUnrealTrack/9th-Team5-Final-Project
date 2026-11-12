#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASQuestEntryWidget.generated.h"
class UASQuestEntryViewModel;
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASQuestEntryWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 void SetViewModel(UASQuestEntryViewModel* Model);
protected:
 virtual void NativeConstruct() override;
private:
 UPROPERTY(Transient) TObjectPtr<UASQuestEntryViewModel> ViewModel;
};
