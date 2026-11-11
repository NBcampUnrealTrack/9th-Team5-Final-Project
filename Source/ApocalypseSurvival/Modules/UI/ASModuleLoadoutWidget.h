#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleLoadoutWidget.generated.h"

DECLARE_DELEGATE_OneParam(FASModuleSlotSelected, int32);

/** Shared equipment display for lobby previews and the replicated in-run loadout. */
UCLASS()
class APOCALYPSESURVIVAL_API UASModuleLoadoutWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Modules|ViewModel")
	class UASModuleLoadoutViewModel* GetViewModel() const { return ViewModel; }
	void ShowLobbyLoadout(const TArray<FASModuleInstanceData>& Instances);
	void ShowAppliedLoadout();
	/** Tall sidebar for the module menu; existing inventory tabs retain their horizontal layout. */
	void SetSidebarLayout(bool bEnabled, int32 HighlightedSlot = INDEX_NONE);
	FASModuleSlotSelected OnSlotSelected;
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
private:
	UFUNCTION() void Refresh();
	UPROPERTY(Transient) TObjectPtr<class UVerticalBox> Rows;
	UPROPERTY(Transient) TObjectPtr<UASModuleLoadoutViewModel> ViewModel;
	UPROPERTY(Transient) TArray<TObjectPtr<class UBorder>> SlotCards;
	TOptional<TArray<FASModuleInstanceData>> PreviewLoadout;
	bool bSidebarLayout = false;
	int32 HighlightedSlot = INDEX_NONE;
};
