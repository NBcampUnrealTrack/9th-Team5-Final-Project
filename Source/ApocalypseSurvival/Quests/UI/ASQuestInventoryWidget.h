#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASQuestInventoryWidget.generated.h"
class UASQuestInventoryViewModel;
class UASQuestEntryViewModel;
class UASQuestEntryWidget;
class UPanelWidget;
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
private:
 UFUNCTION() void Refresh();
 UPROPERTY(Transient) TObjectPtr<UASQuestInventoryViewModel> ViewModel;
 UPROPERTY(Transient) TArray<TObjectPtr<UASQuestEntryViewModel>> Entries;
 UPROPERTY(Transient) TArray<TObjectPtr<UASQuestEntryWidget>> Widgets;
};
