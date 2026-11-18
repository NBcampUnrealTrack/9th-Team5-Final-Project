#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASModuleMenuWidget.generated.h"
class UASModuleLoadoutWidget;
class UASModuleEntryWidget;
class UASModuleMenuViewModel;
class UASModuleEntryViewModel;
class UUniformGridPanel;
class UButton;
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASModuleMenuWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 UASModuleMenuWidget(const FObjectInitializer& Initializer);
 UFUNCTION(BlueprintPure) UASModuleLoadoutWidget* GetLoadoutWidget() const { return LoadoutWidget; }
 UFUNCTION(BlueprintPure) UASModuleMenuViewModel* GetViewModel() const { return ViewModel; }
 UFUNCTION(BlueprintCallable) void SelectModule(FGuid InstanceId);
 UFUNCTION(BlueprintPure) FGuid GetSelectedModuleId() const;
protected:
 virtual void NativeConstruct() override;
 virtual void NativeDestruct() override;
 virtual void NativeTick(const FGeometry& Geometry,float DeltaTime) override;
 virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event) override;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UASModuleLoadoutWidget> LoadoutWidget;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UUniformGridPanel> InventoryGrid;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UButton> EquipButton;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidgetOptional)) TObjectPtr<UButton> UnequipButton;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidget)) TObjectPtr<UButton> CloseButton;
 UPROPERTY(EditDefaultsOnly,Category="Modules|UI") TSoftClassPtr<UASModuleEntryWidget> EntryWidgetClass;
 UPROPERTY(EditDefaultsOnly,Category="Modules|UI",meta=(ClampMin="1")) int32 InventoryColumns=8;
 UPROPERTY(EditDefaultsOnly,Category="Modules|UI",meta=(ClampMin="0")) int32 MinimumInventoryCells=32;
private:
 bool bInventoryRendered=false;
 void Refresh();
 UFUNCTION() void Equip();
 UFUNCTION() void Unequip();
 UFUNCTION() void Close();
 UPROPERTY(Transient) TObjectPtr<UASModuleMenuViewModel> ViewModel;
 UPROPERTY(Transient) TArray<TObjectPtr<UASModuleEntryViewModel>> RenderedEntries;
};
