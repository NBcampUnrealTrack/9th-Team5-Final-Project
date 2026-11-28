#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASQuestDialogueWidget.generated.h"
class UASQuestDialogueComponent;
class UASQuestDialogueViewModel;
class UButton;
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASQuestDialogueWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 void ShowLine(UASQuestDialogueComponent* InDialogue,const FText& Speaker,const FText& Line,const FText& ContinueLabel);
protected:
 virtual void NativeConstruct() override;
 virtual void NativeDestruct() override;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UButton> ContinueButton;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UButton> CloseButton;
private:
 void RefreshContinueVisibility();
 UFUNCTION() void Continue();
 UFUNCTION() void Close();
 TWeakObjectPtr<UASQuestDialogueComponent> Dialogue;
 UPROPERTY(Transient) TObjectPtr<UASQuestDialogueViewModel> ViewModel;
 FDelegateHandle ContinueLabelChanged;
};
