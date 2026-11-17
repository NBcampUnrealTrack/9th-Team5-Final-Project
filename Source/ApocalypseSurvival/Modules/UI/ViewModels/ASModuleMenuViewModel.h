#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Components/SlateWrapperTypes.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleMenuViewModel.generated.h"
class APlayerController;
class AASLobbyGameState;
class UASModuleComponent;
class UASModuleCollectionSubsystem;
class UASPlayerProfileComponent;
class UASModuleEntryViewModel;
class UASLocalSettingsSubsystem;
DECLARE_MULTICAST_DELEGATE(FASModuleMenuChanged);
USTRUCT(BlueprintType)
struct FASModuleMenuPresentation
{
 GENERATED_BODY()
 UPROPERTY(BlueprintReadOnly) FText Subtitle;
 UPROPERTY(BlueprintReadOnly) FText InventoryTitle;
 UPROPERTY(BlueprintReadOnly) FText Count;
 UPROPERTY(BlueprintReadOnly) FText Status;
 UPROPERTY(BlueprintReadOnly) FText EquipLabel;
 UPROPERTY(BlueprintReadOnly) FText Controls;
 UPROPERTY(BlueprintReadOnly) bool bCanEquip=false;
 UPROPERTY(BlueprintReadOnly) bool bCanUnequip=false;
 UPROPERTY(BlueprintReadOnly) ESlateVisibility EditVisibility=ESlateVisibility::Collapsed;
};
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASModuleMenuViewModel : public UMVVMViewModelBase
{
 GENERATED_BODY()
public:
 void Initialize(APlayerController* Player);
 void Shutdown();
 void ObserveSources();
 virtual UWorld* GetWorld() const override;
 UFUNCTION() void Refresh();
 UFUNCTION(BlueprintCallable) void SelectModule(FGuid InstanceId);
 UFUNCTION(BlueprintCallable) void SelectSlot(int32 SlotIndex);
 UFUNCTION(BlueprintCallable) void EquipSelectedModule();
 UFUNCTION(BlueprintCallable) void ActivateSelection();
 UFUNCTION(BlueprintCallable) void Unequip() { Equip(FGuid()); }
 FGuid GetSelectedModuleId() const { return SelectedModuleId; }
 int32 GetSelectedSlot() const { return SelectedSlot; }
 bool IsEditable() const { return bCurrentEditable; }
 TArray<FASModuleInstanceData> GetDisplayedLoadout() const;
 UPROPERTY(BlueprintReadOnly, FieldNotify) FASModuleMenuPresentation Presentation;
 UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<UASModuleEntryViewModel>> InventoryEntries;
 UPROPERTY(BlueprintReadOnly) TObjectPtr<UASModuleEntryViewModel> SelectedEntry;
 UPROPERTY(Transient) TObjectPtr<UASModuleEntryViewModel> EmptySelection;
 FASModuleMenuChanged OnChanged;
private:
 APlayerController* GetOwningPlayer() const { return OwnerController.Get(); }
 FText GetSelectedEquipBlockReason() const;
 int32 GetEquipTargetSlot() const;
 bool IsInspectingEquippedSlot() const;
 bool CanEquipSelectedModule() const;
 bool CanUnequipSelectedSlot() const;
 void Equip(FGuid InstanceId);
 TWeakObjectPtr<APlayerController> OwnerController;
 TWeakObjectPtr<UASModuleCollectionSubsystem> Collection;
 TWeakObjectPtr<UASModuleComponent> Modules;
 TWeakObjectPtr<AASLobbyGameState> Lobby;
 TWeakObjectPtr<UASPlayerProfileComponent> Profile;
 TWeakObjectPtr<UASLocalSettingsSubsystem> InputSettings;
 TArray<FASModuleInstanceData> CachedAvailable;
 TArray<FASModuleInstanceData> CachedEquipped;
 bool bCurrentEditable=false;
 bool bCanUnequip=false;
 int32 SelectedSlot=0;
 FGuid SelectedModuleId;
 bool bSelectedFromLoadout=false;
 FText Error;
};
