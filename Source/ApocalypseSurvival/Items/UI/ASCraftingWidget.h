#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Items/UI/ASPlayerMenuTabsWidget.h"
#include "Types/SlateEnums.h"
#include "ASCraftingWidget.generated.h"

class UPanelWidget;
class UImage;
class UTextBlock;
class UButton;
class UComboBoxString;
class UEditableTextBox;
class UScrollBox;
class UASCraftingViewModel;
class UASCraftingEntryViewModel;
class UASCraftingEntryWidget;

/** Recipe browser, selected weapon preview, and material list authored in WBP_Crafting. */
UCLASS(Blueprintable)
class APOCALYPSESURVIVAL_API UASCraftingWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	UASCraftingWidget(const FObjectInitializer& ObjectInitializer);
	UFUNCTION(BlueprintPure, Category="Crafting|ViewModel")
	UASCraftingViewModel* GetViewModel() const { return ViewModel; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual void NativePreConstruct() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
private:
	UFUNCTION() void SelectMenuTab(EASPlayerMenuTab Tab);
	UPROPERTY(meta=(BindWidget)) TObjectPtr<UASPlayerMenuTabsWidget> MenuTabs;
	UFUNCTION() void Refresh();
	UFUNCTION() void Craft();
	UFUNCTION() void Close();
	UFUNCTION() void OnRecipeSearchChanged(const FText& Search);
	UFUNCTION() void OnRecipeCategoryChanged(FString Category, ESelectInfo::Type SelectionType);
	void ApplyRecipeFilter(const FText& Search, const FString& Category);
	void RefreshRecipeFilters();
	void ScrollToSelectedRecipe();
	void Populate(UPanelWidget* Panel, const TArray<TObjectPtr<UASCraftingEntryViewModel>>& Entries, TSubclassOf<UASCraftingEntryWidget> Class);
	bool bRefreshingRecipeFilters = false;
	UPROPERTY(Transient) TObjectPtr<UASCraftingViewModel> ViewModel;
	UPROPERTY(Transient) TArray<TObjectPtr<UASCraftingEntryViewModel>> RenderedRecipes;
	UPROPERTY(Transient) TArray<TObjectPtr<UASCraftingEntryViewModel>> RenderedMaterials;
	UPROPERTY(EditDefaultsOnly, Category="Crafting|UI") TSubclassOf<UASCraftingEntryWidget> RecipeEntryClass;
	UPROPERTY(EditDefaultsOnly, Category="Crafting|UI") TSubclassOf<UASCraftingEntryWidget> MaterialEntryClass;
	// Retain legacy serialized fields; runtime defaults now come from Frontend settings.
	UPROPERTY(meta=(DeprecatedProperty)) TSoftClassPtr<UASCraftingEntryWidget> DefaultRecipeEntryClass;
	UPROPERTY(meta=(DeprecatedProperty)) TSoftClassPtr<UASCraftingEntryWidget> DefaultMaterialEntryClass;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true")) TObjectPtr<UPanelWidget> RecipeList;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true")) TObjectPtr<UPanelWidget> MaterialList;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UEditableTextBox> RecipeSearch;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UComboBoxString> RecipeCategory;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UScrollBox> RecipeScroll;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UScrollBox> DetailScroll;
	UPROPERTY(meta=(BindWidgetOptional)) TObjectPtr<UScrollBox> MaterialScroll;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true")) TObjectPtr<UImage> ResultIcon;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true")) TObjectPtr<UTextBlock> ResultFallback;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidgetOptional, AllowPrivateAccess="true")) TObjectPtr<UTextBlock> EmptyRecipesText;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidget, AllowPrivateAccess="true")) TObjectPtr<UButton> CraftButton;
	UPROPERTY(BlueprintReadOnly, Category="UI", meta=(BindWidget, AllowPrivateAccess="true")) TObjectPtr<UButton> CloseButton;
};
