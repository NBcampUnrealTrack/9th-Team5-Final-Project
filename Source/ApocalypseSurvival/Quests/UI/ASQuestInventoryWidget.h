#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASQuestInventoryWidget.generated.h"
class UASQuestInventoryViewModel;
class UASQuestEntryViewModel;
class UASQuestEntryWidget;
class UPanelWidget;
class UButton;
class UTextBlock;
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASQuestInventoryWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 UASQuestInventoryWidget(const FObjectInitializer& Initializer);
 UFUNCTION(BlueprintPure) UASQuestInventoryViewModel* GetViewModel() const { return ViewModel; }
protected:
 virtual void NativeConstruct() override;
 virtual void NativeDestruct() override;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UPanelWidget> EntriesPanel;
 UPROPERTY(EditDefaultsOnly,Category="Quest|UI") TSoftClassPtr<UASQuestEntryWidget> EntryWidgetClass;
 UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> InProgressTabButton;
 UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UButton> CompletedTabButton;
 UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> InProgressTabText;
 UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UTextBlock> CompletedTabText;
private:
 UFUNCTION() void Refresh();
 UFUNCTION() void ShowInProgress();
 UFUNCTION() void ShowCompleted();
 UPROPERTY(Transient) TObjectPtr<UASQuestInventoryViewModel> ViewModel;
 UPROPERTY(Transient) TArray<TObjectPtr<UASQuestEntryViewModel>> Entries;
 UPROPERTY(Transient) TArray<TObjectPtr<UASQuestEntryWidget>> Widgets;
};
