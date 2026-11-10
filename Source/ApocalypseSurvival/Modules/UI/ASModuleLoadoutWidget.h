#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Modules/Data/ASModuleTypes.h"
#include "ASModuleLoadoutWidget.generated.h"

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
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	UFUNCTION() void Refresh();
	UPROPERTY(Transient) TObjectPtr<class UVerticalBox> Rows;
	UPROPERTY(Transient) TObjectPtr<UASModuleLoadoutViewModel> ViewModel;
	TOptional<TArray<FASModuleInstanceData>> PreviewLoadout;
};
