#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Items/UI/ViewModels/ASPlayerMenuTypes.h"
#include "ASPlayerMenuTabsWidget.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FASMenuTabSelected, EASPlayerMenuTab, Tab);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FASMenuCloseRequested);

/** Retains the tab identity for a UButton's parameterless click delegate. */
UCLASS()
class UASPlayerMenuTabAction : public UObject
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<class UASPlayerMenuTabsWidget> Owner;
	EASPlayerMenuTab Tab = EASPlayerMenuTab::Inventory;
	UFUNCTION() void Execute();
};

/** The same navigation is used by inventory, quests, modules and the separate crafting window. */
UCLASS()
class APOCALYPSESURVIVAL_API UASPlayerMenuTabsWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void ConfigureScreen(EASPlayerMenuTab Screen);
	void SetActiveTab(EASPlayerMenuTab Tab);
	void RequestTab(EASPlayerMenuTab Tab);
	UFUNCTION(BlueprintPure, Category = "UI|ViewModel")
	class UASPlayerMenuViewModel* GetViewModel() const { return ViewModel; }
	UPROPERTY(BlueprintAssignable) FASMenuTabSelected OnTabSelected;
	UPROPERTY(BlueprintAssignable) FASMenuCloseRequested OnCloseRequested;
protected:
	/** Empty uses Project Settings > Game > Frontend > Navigation. */
	UPROPERTY(EditDefaultsOnly, Category="UI|Navigation", meta=(TitleProperty="Tab")) TArray<FASPlayerMenuTabDefinition> TabDefinitions;
	UPROPERTY(EditDefaultsOnly, Category="UI|Navigation") FName CloseButtonName = TEXT("MenuClose");
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	void Refresh();
	UPROPERTY(Transient) TObjectPtr<UASPlayerMenuViewModel> ViewModel;
	UFUNCTION() void Inventory();
	UFUNCTION() void Quest();
	UFUNCTION() void Modules();
	UFUNCTION() void Crafting();
	UFUNCTION() void Close();
	UPROPERTY(Transient) TArray<TObjectPtr<class UButton>> Buttons;
	UPROPERTY(Transient) TArray<TObjectPtr<class UTextBlock>> Labels;
	UPROPERTY(Transient) TArray<TObjectPtr<class UBorder>> Indicators;
	UPROPERTY(Transient) TArray<TObjectPtr<UASPlayerMenuTabAction>> TabActions;
};
