#pragma once
#include "CoreMinimal.h"
#include "MVVMViewModelBase.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleLoadoutViewModel.generated.h"

class APlayerController;
class APawn;
class UASModuleEntryViewModel;
DECLARE_DELEGATE_OneParam(FASLoadoutSlotSelected,int32);

USTRUCT(BlueprintType)
struct FASModuleSlotPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FText SlotLabel;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FText Description;
	UPROPERTY(BlueprintReadOnly) FText Effects;
	UPROPERTY(BlueprintReadOnly) bool bEquipped = false;
	bool operator==(const FASModuleSlotPresentation& Other) const { return SlotLabel.EqualTo(Other.SlotLabel) && Name.EqualTo(Other.Name) && Description.EqualTo(Other.Description) && Effects.EqualTo(Other.Effects) && bEquipped == Other.bEquipped; }
};

USTRUCT(BlueprintType)
struct FASModuleLoadoutPresentation
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TArray<FASModuleSlotPresentation> Slots;
	bool operator==(const FASModuleLoadoutPresentation& Other) const { return Slots == Other.Slots; }
};

/** Shared equipment presentation; defaults to the replicated in-run loadout. */
UCLASS(BlueprintType)
class APOCALYPSESURVIVAL_API UASModuleLoadoutViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
public:
	void Initialize(APlayerController* Controller);
	void Shutdown();
	void SetPreviewLoadout(const TArray<FASModuleInstanceData>& Instances);
	void ClearPreviewLoadout();
	void SetHighlightedSlot(int32 SlotIndex);
	void SetSlotSelectionEnabled(bool bEnabled);
	FASLoadoutSlotSelected OnSlotSelected;
	UPROPERTY(BlueprintReadOnly,Transient) TArray<TObjectPtr<UASModuleEntryViewModel>> EntryModels;
	bool IsPreviewingLoadout() const { return PreviewLoadout.IsSet(); }
	virtual void BeginDestroy() override;
	UFUNCTION(BlueprintCallable, Category = "Modules|ViewModel") void Refresh();
	UPROPERTY(BlueprintReadOnly, FieldNotify, Category = "Modules|ViewModel") FASModuleLoadoutPresentation Presentation;
private:
	void UpdateEntries();
	TArray<FASModuleInstanceData> DisplayedInstances;
	int32 HighlightedSlot=INDEX_NONE;
	bool bCanSelectSlots=false;
	UFUNCTION() void HandlePawnChanged(APawn* Pawn);
	TWeakObjectPtr<APlayerController> Player;
	TWeakObjectPtr<class AASPlayerController> ObservedController;
	TWeakObjectPtr<class UASModuleComponent> Modules;
	TOptional<TArray<FASModuleInstanceData>> PreviewLoadout;
};
