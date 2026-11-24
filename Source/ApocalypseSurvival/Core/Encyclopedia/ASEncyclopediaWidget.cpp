#include "Core/Encyclopedia/ASEncyclopediaWidget.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ComboBoxString.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/WrapBox.h"
#include "Core/Settings/ASLocalSettingsSubsystem.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"

namespace
{
void RenderIcon(UImage& Image, UWidget& Frame, const TSoftObjectPtr<UTexture2D>& Asset)
{
	UTexture2D* Texture = Asset.IsNull() ? nullptr : Asset.LoadSynchronous();
	Image.SetBrushFromTexture(Texture, true);
	Frame.SetVisibility(Texture ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}
}

const FName UASEncyclopediaWidget::ScreenName(TEXT("Encyclopedia"));

void UASEncyclopediaEntryWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	DefaultSurface = EntrySurface->GetBrushColor();
	EntryButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ClickEntry);
}

void UASEncyclopediaEntryWidget::SetEntry(const FASEncyclopediaEntry& Entry, const FLinearColor* RarityTextColor)
{
	EntryId = Entry.Id;
	EntryName->SetText(Entry.Name);
	EntryCategory->SetText(Entry.Category);
	EntryStatus->SetText(Entry.Status);
	if (RarityTextColor)
	{
		EntryName->SetColorAndOpacity(FSlateColor(*RarityTextColor));
		EntryStatus->SetColorAndOpacity(FSlateColor(*RarityTextColor));
	}
	EntryStatus->SetVisibility(Entry.Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	const float Opacity = Entry.bLocked ? LockedContentOpacity : 1.0f;
	EntryName->SetRenderOpacity(Opacity);
	EntryCategory->SetRenderOpacity(Opacity);
	EntryIcon->SetRenderOpacity(Opacity);
	RenderIcon(*EntryIcon, *EntryIconFrame, Entry.Icon);
}

void UASEncyclopediaEntryWidget::SetSelected(FName SelectedId)
{
	EntrySurface->SetBrushColor(EntryId == SelectedId ? SelectedSurface : DefaultSurface);
}

void UASEncyclopediaEntryWidget::ClickEntry()
{
	OnEntryClicked.Broadcast(EntryId);
}

void UASEncyclopediaWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	DefaultDetailNameColor = DetailName->GetColorAndOpacity();
	DefaultDetailStatusColor = DetailStatus->GetColorAndOpacity();
}

void UASEncyclopediaWidget::NativeConstruct()
{
	Super::NativeConstruct();
	ItemsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowItems);
	ModulesButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowModules);
	RelicsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowRelics);
	MonstersButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ShowMonsters);
	CloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CloseEncyclopedia);
	CategoryFilter->OnSelectionChanged.AddUniqueDynamic(this, &ThisClass::ChangeCategory);
	const FKey Shortcut = GetShortcut();
	const FText ShortcutLabel = Shortcut == EKeys::Semicolon ? FText::FromString(TEXT(";")) : Shortcut.GetDisplayName();
	CloseHintText->SetText(FText::Format(NSLOCTEXT("ASEncyclopedia", "CloseShortcuts", "{0} / Esc  닫기"), ShortcutLabel));

	ViewModel = NewObject<UASEncyclopediaViewModel>(this);
	using FFields = UASEncyclopediaViewModel::FFieldNotificationClassDescriptor;
	using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
	ViewModel->AddFieldValueChangedDelegate(FFields::ActiveTab, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderTab(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::VisibleEntries, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderEntries(); }));
	ViewModel->AddFieldValueChangedDelegate(FFields::SelectedEntry, FDelegate::CreateWeakLambda(this,
		[this](UObject*, UE::FieldNotification::FFieldId) { RenderSelection(); }));
	ViewModel->Initialize(GetOwningPlayer());
	RenderTab();
}

void UASEncyclopediaWidget::NativeDestruct()
{
	if (ViewModel)
	{
		ViewModel->RemoveAllFieldValueChangedDelegates(this);
		ViewModel->Shutdown();
		ViewModel = nullptr;
	}
	Super::NativeDestruct();
}

FKey UASEncyclopediaWidget::GetShortcut() const
{
	const auto* Local = GetOwningLocalPlayer();
	const auto* Settings = Local ? Local->GetSubsystem<UASLocalSettingsSubsystem>() : nullptr;
	return Settings ? Settings->GetMenuShortcutKey(EASMenuShortcut::ToggleEncyclopedia)
		: GetDefault<UASFrontendSettings>()->GetShortcutDefault(EASMenuShortcut::ToggleEncyclopedia);
}

FReply UASEncyclopediaWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == GetShortcut() || Event.GetKey() == EKeys::Escape)
	{
		if (!Event.IsRepeat())
		{
			if (CategoryFilter->IsOpen() && Event.GetKey() == EKeys::Escape)
				return Super::NativeOnPreviewKeyDown(Geometry, Event);
			CloseEncyclopedia();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UASEncyclopediaWidget::CloseEncyclopedia()
{
	if (const auto* Local = GetOwningLocalPlayer())
		if (auto* UI = Local->GetSubsystem<UASUIManagerSubsystem>()) UI->CloseScreen(ScreenName);
}

void UASEncyclopediaWidget::ShowItems() { if (ViewModel) ViewModel->SelectTab(EASEncyclopediaTab::Items); }
void UASEncyclopediaWidget::ShowModules() { if (ViewModel) ViewModel->SelectTab(EASEncyclopediaTab::Modules); }
void UASEncyclopediaWidget::ShowRelics() { if (ViewModel) ViewModel->SelectTab(EASEncyclopediaTab::Relics); }
void UASEncyclopediaWidget::ShowMonsters() { if (ViewModel) ViewModel->SelectTab(EASEncyclopediaTab::Monsters); }

void UASEncyclopediaWidget::ChangeCategory(FString Value, ESelectInfo::Type SelectionType)
{
	if (!ViewModel || SelectionType == ESelectInfo::Direct) return;
	ViewModel->SelectFilter(CategoryFilter->FindOptionIndex(Value));
	EntryList->ScrollToStart();
}

void UASEncyclopediaWidget::RenderTab()
{
	const UButton* ActiveButton = nullptr;
	switch (ViewModel->ActiveTab)
	{
	case EASEncyclopediaTab::Items: ActiveButton = ItemsButton; break;
	case EASEncyclopediaTab::Modules: ActiveButton = ModulesButton; break;
	case EASEncyclopediaTab::Relics: ActiveButton = RelicsButton; break;
	case EASEncyclopediaTab::Monsters: ActiveButton = MonstersButton; break;
	}
	for (auto* Button : {ItemsButton.Get(), ModulesButton.Get(), RelicsButton.Get(), MonstersButton.Get()})
		Button->SetBackgroundColor(Button == ActiveButton ? ActiveTabColor : InactiveTabColor);

	// Keeping the shared first option preserves the combo box's selected label when tabs change.
	if (CategoryFilter->GetOptionCount() == 0) CategoryFilter->AddOption(ViewModel->FilterOptions[0].ToString());
	CategoryFilter->SetSelectedIndex(0);
	for (int32 Index = CategoryFilter->GetOptionCount() - 1; Index > 0; --Index)
		CategoryFilter->RemoveOption(CategoryFilter->GetOptionAtIndex(Index));
	for (int32 Index = 1; Index < ViewModel->FilterOptions.Num(); ++Index)
		CategoryFilter->AddOption(ViewModel->FilterOptions[Index].ToString());
	CategoryFilter->SetSelectedIndex(ViewModel->GetFilterIndex());
	EntryList->ScrollToStart();
}

void UASEncyclopediaWidget::RenderEntries()
{
	EmptyText->SetText(ViewModel->EmptyMessage);
	EmptyText->SetVisibility(ViewModel->VisibleEntries.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	EntryCountText->SetText(ViewModel->CountText);
	EntryGrid->ClearChildren();
	const auto TileClass = ViewModel->ActiveTab == EASEncyclopediaTab::Monsters && MonsterEntryWidgetClass
		? MonsterEntryWidgetClass : EntryWidgetClass;
	if (!TileClass) return;

	for (const FASEncyclopediaEntry& Entry : ViewModel->VisibleEntries)
	{
		auto* Tile = CreateWidget<UASEncyclopediaEntryWidget>(GetOwningPlayer(), TileClass);
		if (!Tile) continue;
		Tile->SetEntry(Entry, GetRarityTextColor(Entry));
		Tile->OnEntryClicked.AddUObject(ViewModel, &UASEncyclopediaViewModel::SelectEntry);
		EntryGrid->AddChildToWrapBox(Tile);
	}
}

void UASEncyclopediaWidget::RenderSelection()
{
	const FASEncyclopediaEntry& Entry = ViewModel->SelectedEntry;
	for (UWidget* Child : EntryGrid->GetAllChildren())
		if (auto* Tile = Cast<UASEncyclopediaEntryWidget>(Child)) Tile->SetSelected(Entry.Id);

	const bool bHasSelection = !Entry.Id.IsNone();
	DetailScroll->SetVisibility(bHasSelection ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	DetailHintText->SetVisibility(!bHasSelection && !ViewModel->VisibleEntries.IsEmpty()
		? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	DetailScroll->ScrollToStart();
	DetailName->SetText(Entry.Name);
	DetailCategory->SetText(Entry.Category);
	DetailStatus->SetText(Entry.Status);
	const FLinearColor* RarityTextColor = GetRarityTextColor(Entry);
	DetailName->SetColorAndOpacity(RarityTextColor ? FSlateColor(*RarityTextColor) : DefaultDetailNameColor);
	DetailStatus->SetColorAndOpacity(RarityTextColor ? FSlateColor(*RarityTextColor) : DefaultDetailStatusColor);
	DetailStatus->SetVisibility(Entry.Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	DetailDescription->SetText(Entry.Description);
	DetailDescription->SetVisibility(Entry.Description.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	UnlockPanel->SetVisibility(Entry.bLocked ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	UnlockText->SetText(Entry.UnlockCondition);
	const bool bMonster = ViewModel->ActiveTab == EASEncyclopediaTab::Monsters;
	if (bMonster)
	{
		DetailIconFrame->SetVisibility(ESlateVisibility::Collapsed);
		RenderIcon(*MonsterPortrait, *MonsterPortraitFrame, Entry.Icon);
	}
	else
	{
		MonsterPortraitFrame->SetVisibility(ESlateVisibility::Collapsed);
		RenderIcon(*DetailIcon, *DetailIconFrame, Entry.Icon);
	}
}

const FLinearColor* UASEncyclopediaWidget::GetRarityTextColor(const FASEncyclopediaEntry& Entry) const
{
	return ViewModel->ActiveTab == EASEncyclopediaTab::Items && !Entry.Id.IsNone()
		? ItemRarityTextColors.Find(Entry.Rarity)
		: nullptr;
}
