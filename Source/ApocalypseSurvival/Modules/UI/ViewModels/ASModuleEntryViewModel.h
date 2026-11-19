#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "Styling/SlateBrush.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleEntryViewModel.generated.h"
class UTexture2D;
class UAbilitySystemComponent;
DECLARE_DELEGATE(FASModuleEntryAction);
USTRUCT(BlueprintType)
struct FASModuleEntryPresentation
{
 GENERATED_BODY()
 UPROPERTY(BlueprintReadOnly) FText Name;
 UPROPERTY(BlueprintReadOnly) FText Description;
 UPROPERTY(BlueprintReadOnly) FText Effects;
 UPROPERTY(BlueprintReadOnly) FText Category;
 UPROPERTY(BlueprintReadOnly) FText SlotLabel;
 UPROPERTY(BlueprintReadOnly) FText Tooltip;
 UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Icon;
 UPROPERTY(BlueprintReadOnly) FSlateBrush IconBrush;
 UPROPERTY(BlueprintReadOnly) ESlateVisibility IconVisibility = ESlateVisibility::Collapsed;
 UPROPERTY(BlueprintReadOnly) ESlateVisibility FallbackVisibility = ESlateVisibility::Visible;
 UPROPERTY(BlueprintReadOnly) ESlateVisibility SelectionVisibility = ESlateVisibility::Collapsed;
 UPROPERTY(BlueprintReadOnly) ESlateVisibility EquippedVisibility = ESlateVisibility::Collapsed;
 UPROPERTY(BlueprintReadOnly) bool bCanSelect = false;
};
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASModuleEntryViewModel : public UMVVMViewModelBase
{
 GENERATED_BODY()
public:
 void SetModule(const FASModuleInstanceData& Module, bool bSelected, bool bEquipped, bool bCanSelect, int32 Slot = INDEX_NONE);
 void SetOptionAbilitySystem(UAbilitySystemComponent* ASC);
 UFUNCTION(BlueprintCallable) void Select() { if (Presentation.bCanSelect) OnSelect.ExecuteIfBound(); }
 UPROPERTY(BlueprintReadOnly, FieldNotify) FASModuleEntryPresentation Presentation;
 FASModuleEntryAction OnSelect;
 FGuid InstanceId;
private:
 FASModuleInstanceData CachedModule;
 TWeakObjectPtr<UAbilitySystemComponent> OptionAbilitySystem;
 bool bHasData=false;
 int32 CachedSlot=INDEX_NONE;
};
