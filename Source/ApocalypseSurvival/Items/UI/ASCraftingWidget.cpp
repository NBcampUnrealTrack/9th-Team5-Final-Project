#include "Items/UI/ASCraftingWidget.h"
#include "Items/UI/ASCraftingEntryWidget.h"
#include "Items/UI/ViewModels/ASCraftingViewModel.h"
#include "Items/UI/ViewModels/ASCraftingEntryViewModel.h"
#include "Items/UI/ASItemViewBinding.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/EditableTextBox.h"
#include "Components/PanelWidget.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Items/UI/ASMenuStyle.h"
#include "Items/UI/ViewModels/ASPlayerMenuViewModel.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "InputCoreTypes.h"

namespace
{
void ResetScroll(UScrollBox* ScrollBox)
{
	if (ScrollBox)
	{
		ScrollBox->EndInertialScrolling();
		ScrollBox->ScrollToStart();
	}
}
}

TSharedRef<SWidget> UASCraftingWidget::RebuildWidget()
{
	return Super::RebuildWidget();
}

void UASCraftingWidget::SelectMenuTab(EASPlayerMenuTab Tab)
{
	if (MenuTabs && MenuTabs->GetViewModel()) MenuTabs->GetViewModel()->RequestTab(Tab);
}

FReply UASCraftingWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() != EKeys::Escape && RecipeSearch && (RecipeSearch->HasKeyboardFocus() || RecipeSearch->HasFocusedDescendants()))
	{
		return Super::NativeOnPreviewKeyDown(Geometry, Event);
	}
	AASPlayerController* PC = Cast<AASPlayerController>(GetOwningPlayer());
	if (PC && PC->IsMenuShortcutKey(EASMenuShortcut::ToggleQuestJournal, Event.GetKey()))
	{
		if (!Event.IsRepeat()) PC->ToggleQuestJournal();
		return FReply::Handled();
	}
	if (Event.GetKey() == EKeys::Escape || (PC && (PC->IsInventoryToggleKey(Event.GetKey()) || PC->IsCraftingToggleKey(Event.GetKey()))))
	{
		if (!Event.IsRepeat()) Close();
		return FReply::Handled();
	}
	if (PC && PC->IsMenuShortcutKey(EASMenuShortcut::CraftSelectedRecipe, Event.GetKey()))
	{
		if (!Event.IsRepeat()) Craft();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

UASCraftingWidget::UASCraftingWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UASCraftingWidget::Populate(UPanelWidget* Panel, const TArray<TObjectPtr<UASCraftingEntryViewModel>>& Entries, TSubclassOf<UASCraftingEntryWidget> Class)
{
	if (!Panel || !Class) return;
	Panel->ClearChildren();
	for (UASCraftingEntryViewModel* Entry : Entries)
	{
		UASCraftingEntryWidget* Widget = nullptr;
#if WITH_EDITOR
		if (IsDesignTime())
		{
			Widget = NewObject<UASCraftingEntryWidget>(WidgetTree, Class);
			Widget->SetDesignerFlags(GetDesignerFlags()); Widget->Initialize();
		}
		else
#endif
		Widget = CreateWidget<UASCraftingEntryWidget>(GetOwningPlayer(), Class);
		if (Widget) { Widget->SetViewModel(Entry); Panel->AddChild(Widget); }
	}
}

void UASCraftingWidget::NativePreConstruct()
{
	if (IsDesignTime())
	{
		TArray<TObjectPtr<UASCraftingEntryViewModel>> Recipes, Materials;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			auto* Entry = NewObject<UASCraftingEntryViewModel>(this);
			Entry->Initialize(nullptr, nullptr, NAME_None, NSLOCTEXT("ASCrafting", "PreviewWeapon", "무기 이름"), Index == 0 ? NSLOCTEXT("ASCrafting", "Melee", "근접 무기") : FText::GetEmpty());
			Entry->Update(NSLOCTEXT("ASCrafting", "Available", "제작 가능"), true, true, Index == 0); Recipes.Add(Entry);
		}
		for (int32 Index = 0; Index < 3; ++Index)
		{
			auto* Entry = NewObject<UASCraftingEntryViewModel>(this);
			Entry->Initialize(nullptr, nullptr, NAME_None, NSLOCTEXT("ASCrafting", "PreviewMaterial", "재료 이름"));
			Entry->Update(FText::FromString(TEXT("2 / 5")), false, true); Materials.Add(Entry);
		}
		Populate(RecipeList, Recipes, RecipeEntryClass ? RecipeEntryClass.Get() : GetDefault<UASFrontendSettings>()->CraftingRecipeEntryClass.LoadSynchronous());
		Populate(MaterialList, Materials, MaterialEntryClass ? MaterialEntryClass.Get() : GetDefault<UASFrontendSettings>()->CraftingMaterialEntryClass.LoadSynchronous());
		if (ResultIcon) ResultIcon->SetVisibility(ESlateVisibility::Collapsed);
		if (ResultFallback) ResultFallback->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	Super::NativePreConstruct();
}

void UASCraftingWidget::NativeConstruct()
{
	if (MenuTabs) MenuTabs->ConfigureScreen(EASPlayerMenuTab::Crafting);
	SetIsFocusable(true);
	if (!ViewModel) ViewModel = NewObject<UASCraftingViewModel>(this);
	ViewModel->Initialize(GetOwningPlayer());
	Super::NativeConstruct();
	ASItemViewBinding::Set(this, TEXT("CraftingVM"), ViewModel);
	if (CraftButton) CraftButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Craft);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::Close);
	if (RecipeSearch)
	{
		RecipeSearch->OnTextChanged.AddUniqueDynamic(this, &ThisClass::OnRecipeSearchChanged);
	}
	if (RecipeCategory)
	{
		const TArray<FString>& Categories = ViewModel->GetRecipeCategories();
		for (int32 Index = RecipeCategory->GetOptionCount() - 1; Index >= 0; --Index)
		{
			const FString Option = RecipeCategory->GetOptionAtIndex(Index);
			if (!Categories.Contains(Option)) RecipeCategory->RemoveOption(Option);
		}
		for (const FString& Category : Categories)
		{
			if (RecipeCategory->FindOptionIndex(Category) == INDEX_NONE) RecipeCategory->AddOption(Category);
		}
		RecipeCategory->RefreshOptions();
		RecipeCategory->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::OnRecipeCategoryChanged);
	}
	RefreshRecipeFilters();
	ResetScroll(RecipeScroll);
	ResetScroll(DetailScroll);
	ResetScroll(MaterialScroll);
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	ViewModel->RemoveAllFieldValueChangedDelegates(this);
	using FFields = UASCraftingViewModel::FFieldNotificationClassDescriptor;
	for (UE::FieldNotification::FFieldId Field : {FFields::RecipeEntries, FFields::MaterialEntries, FFields::ResultIcon,
		FFields::SelectedRecipe, FFields::bAwaitingResult, FFields::RecipeSearchText, FFields::RecipeCategoryFilter})
		ViewModel->AddFieldValueChangedDelegate(Field, INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId Changed)
			{
				if (Changed == FFields::RecipeSearchText || Changed == FFields::RecipeCategoryFilter)
				{
					RefreshRecipeFilters();
					return;
				}
				if (Changed == FFields::SelectedRecipe)
				{
					ResetScroll(DetailScroll);
					ResetScroll(MaterialScroll);
				}
				Refresh();
				if (Changed == FFields::SelectedRecipe) ScrollToSelectedRecipe();
			}));
	RenderedRecipes.Reset(); RenderedMaterials.Reset();
	Refresh();
}

void UASCraftingWidget::NativeDestruct()
{
	if (CraftButton) CraftButton->OnClicked.RemoveDynamic(this, &ThisClass::Craft);
	if (CloseButton) CloseButton->OnClicked.RemoveDynamic(this, &ThisClass::Close);
	if (RecipeSearch) RecipeSearch->OnTextChanged.RemoveDynamic(this, &ThisClass::OnRecipeSearchChanged);
	if (RecipeCategory) RecipeCategory->OnSelectionChanged.RemoveDynamic(this, &ThisClass::OnRecipeCategoryChanged);
	if (ViewModel) { ViewModel->RemoveAllFieldValueChangedDelegates(this); ViewModel->Shutdown(); }
	RenderedRecipes.Reset(); RenderedMaterials.Reset();
	Super::NativeDestruct();
}

void UASCraftingWidget::Refresh()
{
	if (!ViewModel) return;
	if (RenderedRecipes != ViewModel->RecipeEntries)
	{
		Populate(RecipeList, ViewModel->RecipeEntries, RecipeEntryClass ? RecipeEntryClass.Get() : GetDefault<UASFrontendSettings>()->CraftingRecipeEntryClass.LoadSynchronous());
		RenderedRecipes = ViewModel->RecipeEntries;
	}
	if (RenderedMaterials != ViewModel->MaterialEntries)
	{
		Populate(MaterialList, ViewModel->MaterialEntries, MaterialEntryClass ? MaterialEntryClass.Get() : GetDefault<UASFrontendSettings>()->CraftingMaterialEntryClass.LoadSynchronous());
		RenderedMaterials = ViewModel->MaterialEntries;
	}
	if (RecipeSearch) RecipeSearch->SetIsEnabled(!ViewModel->bAwaitingResult);
	if (RecipeCategory) RecipeCategory->SetIsEnabled(!ViewModel->bAwaitingResult);
	if (EmptyRecipesText)
	{
		EmptyRecipesText->SetText(ViewModel->GetEmptyRecipeListText());
		EmptyRecipesText->SetVisibility(ViewModel->RecipeEntries.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (ResultIcon) { ResultIcon->SetBrushFromTexture(ViewModel->ResultIcon); ResultIcon->SetVisibility(ViewModel->ResultIcon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (ResultFallback) ResultFallback->SetVisibility(ViewModel->ResultIcon ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void UASCraftingWidget::OnRecipeSearchChanged(const FText& Search)
{
	ApplyRecipeFilter(Search, RecipeCategory ? RecipeCategory->GetSelectedOption() : FString());
}

void UASCraftingWidget::OnRecipeCategoryChanged(FString Category, ESelectInfo::Type)
{
	ApplyRecipeFilter(RecipeSearch ? RecipeSearch->GetText() : FText::GetEmpty(), Category);
}

void UASCraftingWidget::ApplyRecipeFilter(const FText& Search, const FString& Category)
{
	if (!bRefreshingRecipeFilters && ViewModel && ViewModel->SetRecipeFilter(Search, Category)) ResetScroll(RecipeScroll);
}

void UASCraftingWidget::RefreshRecipeFilters()
{
	TGuardValue<bool> Guard(bRefreshingRecipeFilters, true);
	if (RecipeSearch && !RecipeSearch->GetText().EqualTo(ViewModel->RecipeSearchText))
		RecipeSearch->SetText(ViewModel->RecipeSearchText);
	if (RecipeCategory && RecipeCategory->GetSelectedOption() != ViewModel->RecipeCategoryFilter)
		RecipeCategory->SetSelectedOption(ViewModel->RecipeCategoryFilter);
}

void UASCraftingWidget::ScrollToSelectedRecipe()
{
	if (!RecipeScroll || !RecipeList) return;
	for (UWidget* Child : RecipeList->GetAllChildren())
	{
		const auto* Entry = Cast<UASCraftingEntryWidget>(Child);
		if (Entry && Entry->GetViewModel() && Entry->GetViewModel()->GetRecipeId() == ViewModel->SelectedRecipe)
		{
			RecipeScroll->ScrollWidgetIntoView(Child, true);
			return;
		}
	}
}

void UASCraftingWidget::Craft() { if (ViewModel) ViewModel->Craft(); }
void UASCraftingWidget::Close() { if (ViewModel) ViewModel->Close(); }
