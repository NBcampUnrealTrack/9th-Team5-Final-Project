#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ASDeveloperMenuWidget.generated.h"

class UButton;
class UEditableTextBox;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class UWidgetSwitcher;
class UASCheatManager;
class UASDeveloperZoneEventViewModel;

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASDeveloperItemEntryWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetItem(const FText& Label, FSimpleDelegate InOnSelected);

protected:
	virtual void NativeOnInitialized() override;

private:
	UFUNCTION() void SelectItem();
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> ItemButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> ItemNameText;
	FSimpleDelegate OnSelected;
};

UCLASS(Abstract)
class APOCALYPSESURVIVAL_API UASDeveloperMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UASDeveloperMenuWidget(const FObjectInitializer& ObjectInitializer);
	UFUNCTION() void GoBack();
	FSimpleDelegate OnBackRequested;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	enum class EPage : uint8 { Commands, Weapons, Items, ExperienceAmount, ItemAmount };

	UFUNCTION() void ToggleGod();
	UFUNCTION() void ToggleSpawnRing();
	UFUNCTION() void TogglePingTeleport();
	UFUNCTION() void ToggleShowAllCamps();
	UFUNCTION() void ToggleShowAllChests();
	UFUNCTION() void GrantFixedExp();
	UFUNCTION() void OpenExperienceInput();
	UFUNCTION() void KillSelf();
	UFUNCTION() void OpenWeapons();
	UFUNCTION() void OpenItems();
	UFUNCTION() void SkipPhase();
	UFUNCTION() void KillBoss();
	UFUNCTION() void ConfirmAmount();
	UFUNCTION() void OpenZoneEventPopup();
	UFUNCTION() void OpenZoneDangerPopup();
	UFUNCTION() void CloseZoneEventPopup();
	UFUNCTION() void StopZoneEvents();
	UFUNCTION() void UnlockSkillUpgrade();
	UFUNCTION() void UnlockAllSkillUpgrades();
	UFUNCTION() void UnlockSkillUpgradeQ();
	UFUNCTION() void UnlockSkillUpgradeW();
	UFUNCTION() void UnlockSkillUpgradeE();
	UFUNCTION() void UnlockSkillUpgradeR();
	UFUNCTION() void ToggleSkillNoCost();
	UFUNCTION() void ToggleSkillNoCooldown();

	void ShowCommands();
	void ShowItemList(bool bWeapons);
	void SelectItem(FName ItemName, FText ItemLabel);
	void ShowAmountInput(FName ItemName, const FText& ItemLabel);
	void RefreshGodStatus();
	void RefreshMarkerToggleStatuses();
	void RefreshSkillCheatStatuses();
	void RenderZoneEventEntries();
	void RenderZoneEventPopup();
	void RenderZoneEventStatus();
	UASCheatManager* GetCheats() const;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidgetSwitcher> DeveloperPages;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> CommandsPage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> ItemPickerPage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UWidget> AmountPage;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> GodButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> GodStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SpawnRingButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SpawnRingStatusText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> FixedExpButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> CustomExpButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> KillSelfButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> GiveWeaponButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> GiveItemButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> SkipPhaseButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> KillBossButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> BackButton;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> ItemPickerTitle;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UScrollBox> ItemList;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> EmptyItemListText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> AmountTitle;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UEditableTextBox> AmountInput;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> AmountErrorText;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UButton> ConfirmAmountButton;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> ZoneEventSection;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> OpenZoneEventPopupButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> StopCurrentZoneEventsButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> OpenZoneDangerPopupButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ShowAllCampsButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ShowAllCampsStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ShowAllChestsButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ShowAllChestsStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> PingTeleportButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PingTeleportStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ZoneEventResultText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> ZoneEventPopup;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ZoneEventPopupTitle;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UScrollBox> ZoneEventPopupList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ZoneEventPopupStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ZoneEventPopupCloseButton;
	UPROPERTY(Transient) TObjectPtr<UASDeveloperZoneEventViewModel> ZoneEventViewModel;

	//스킬 치트 (WBP에 같은 이름의 위젯이 있을 때만 연결)
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockAllButton;
	//스킬 슬롯별 다음 단계 열기
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockQButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockWButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockEButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillUpgradeUnlockRButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillNoCostButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SkillNoCostStatusText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SkillNoCooldownButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SkillNoCooldownStatusText;

	EPage Page = EPage::Commands;
	FName PendingItemName;
};
