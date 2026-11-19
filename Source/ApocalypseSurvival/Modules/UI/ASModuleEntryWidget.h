#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASModuleEntryWidget.generated.h"
class UASModuleEntryViewModel;
class UButton;
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASModuleEntryWidget : public UUserWidget
{
 GENERATED_BODY()
public:
 void SetViewModel(UASModuleEntryViewModel* Model);
 UFUNCTION(BlueprintPure) UASModuleEntryViewModel* GetViewModel() const { return ViewModel; }
protected:
 virtual void NativeConstruct() override;
 virtual void NativeDestruct() override;
 virtual void NativeOnMouseEnter(const FGeometry& Geometry, const FPointerEvent& Event) override;
 UPROPERTY(BlueprintReadOnly,meta=(BindWidgetOptional)) TObjectPtr<UButton> SelectButton;
private:
 UFUNCTION() void Select();
 UPROPERTY(Transient) TObjectPtr<UASModuleEntryViewModel> ViewModel;
};
