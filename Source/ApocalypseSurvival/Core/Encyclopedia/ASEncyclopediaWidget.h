#pragma once

#include "Blueprint/UserWidget.h"
#include "Core/Encyclopedia/ASEncyclopediaViewModel.h"
#include "ASEncyclopediaWidget.generated.h"

class UBorder;
class UButton;
class UComboBoxString;
class UImage;
class UScrollBox;
class UTextBlock;
class UWrapBox;

DECLARE_MULTICAST_DELEGATE_OneParam(FASEncyclopediaEntryClicked, FName);

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASEncyclopediaEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetEntry(const FASEncyclopediaEntry& Entry, const FLinearColor* RarityTextColor);
	void SetSelected(FName SelectedId);
	FASEncyclopediaEntryClicked OnEntryClicked;

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> EntryButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UBorder> EntrySurface;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EntryName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EntryCategory;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EntryStatus;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> EntryIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> EntryIconFrame;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia|Appearance")
	float LockedContentOpacity = 0.62f;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia|Appearance")
	FLinearColor SelectedSurface = FLinearColor::White;

private:
	UFUNCTION()
	void ClickEntry();

	FName EntryId;
	FLinearColor DefaultSurface;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASEncyclopediaWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	static const FName ScreenName;

	// Tile Blueprint used for the entries in the authored grid.
	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia")
	TSubclassOf<UASEncyclopediaEntryWidget> EntryWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia")
	TSubclassOf<UASEncyclopediaEntryWidget> MonsterEntryWidgetClass;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> ItemsButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> ModulesButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> RelicsButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> MonstersButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UComboBoxString> CategoryFilter;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UScrollBox> EntryList;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWrapBox> EntryGrid;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EntryCountText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EmptyText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UScrollBox> DetailScroll;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> DetailHintText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> DetailIcon;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> DetailIconFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> MonsterPortrait;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> MonsterPortraitFrame;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> DetailName;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> DetailCategory;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> DetailStatus;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> DetailDescription;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> UnlockPanel;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> UnlockText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> CloseHintText;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia|Appearance")
	FLinearColor ActiveTabColor = FLinearColor::White;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia|Appearance")
	FLinearColor InactiveTabColor = FLinearColor::Gray;

	UPROPERTY(EditDefaultsOnly, Category = "Encyclopedia|Appearance")
	TMap<EASLootRarity, FLinearColor> ItemRarityTextColors;

private:
	UFUNCTION() void ShowItems();
	UFUNCTION() void ShowModules();
	UFUNCTION() void ShowRelics();
	UFUNCTION() void ShowMonsters();
	UFUNCTION() void CloseEncyclopedia();
	UFUNCTION() void ChangeCategory(FString Value, ESelectInfo::Type SelectionType);

	void RenderTab();
	void RenderEntries();
	void RenderSelection();
	const FLinearColor* GetRarityTextColor(const FASEncyclopediaEntry& Entry) const;
	FKey GetShortcut() const;

	FSlateColor DefaultDetailNameColor;
	FSlateColor DefaultDetailStatusColor;

	UPROPERTY(Transient)
	TObjectPtr<UASEncyclopediaViewModel> ViewModel;
};
