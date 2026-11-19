#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleLoadoutWidget.generated.h"
class UASModuleLoadoutViewModel;
class UASModuleEntryViewModel;
class UASModuleEntryWidget;
class UPanelWidget;
class UBorder;
DECLARE_DELEGATE_OneParam(FASModuleSlotSelected, int32);
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASModuleLoadoutWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 UASModuleLoadoutWidget(const FObjectInitializer& Initializer);
 UFUNCTION(BlueprintPure) UASModuleLoadoutViewModel* GetViewModel() const { return ViewModel; }
 void ShowLobbyLoadout(const TArray<FASModuleInstanceData>& Instances);
 void ShowAppliedLoadout();
 void SetSidebarLayout(bool bEnabled, int32 Slot = INDEX_NONE);
 void SetSlotSelectionEnabled(bool bEnabled);
 UFUNCTION(BlueprintCallable,Category="Modules|Layout") void SetLayoutOrientation(EOrientation Orientation);
 UFUNCTION(BlueprintPure,Category="Modules|Layout") EOrientation GetLayoutOrientation() const { return LayoutOrientation; }
 FASModuleSlotSelected OnSlotSelected;
protected:
 virtual void NativePreConstruct() override;
 virtual void NativeConstruct() override;
 virtual void NativeDestruct() override;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UPanelWidget> SlotsPanel;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidgetOptional)) TObjectPtr<UBorder> DetailsPanel;
 UPROPERTY(EditDefaultsOnly, Category="Modules|UI") TSoftClassPtr<UASModuleEntryWidget> EntryWidgetClass;
 UPROPERTY(EditDefaultsOnly, Category="Modules|Layout") FMargin EntryPadding = FMargin(0,0,12,12);
 UPROPERTY(EditAnywhere,BlueprintReadOnly,Category="Modules|Layout") TEnumAsByte<EOrientation> LayoutOrientation=Orient_Horizontal;
private:
 UFUNCTION() void Refresh();
 UPROPERTY(Transient) TObjectPtr<UASModuleLoadoutViewModel> ViewModel;
 UPROPERTY(Transient) TArray<TObjectPtr<UASModuleEntryWidget>> EntryWidgets;
 UPROPERTY(Transient) TObjectPtr<UASModuleEntryViewModel> EmptyDetailModel;
 TOptional<TArray<FASModuleInstanceData>> PreviewLoadout;
 bool bCanSelectSlots = false;
 int32 HighlightedSlot = INDEX_NONE;
 int32 DetailSlot = INDEX_NONE;
 bool bSidebarLayout = false;
};
