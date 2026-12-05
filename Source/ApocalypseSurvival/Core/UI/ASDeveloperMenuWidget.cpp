#include "Core/UI/ASDeveloperMenuWidget.h"

#include "AbilitySystemComponent.h"
#include "Characters/Player/ASPlayerCharacter.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Core/Cheats/ASCheatManager.h"
#include "Core/Settings/ASFrontendSettings.h"
#include "GAS/ASAbilityTags.h"
#include "GameFramework/PlayerController.h"
#include "MapSystem/Debug/ASDeveloperZoneEventViewModel.h"
#include "MapSystem/UI/ASMapViewModelSubsystem.h"
#include "Skills/ASSkillTags.h"

#define LOCTEXT_NAMESPACE "ASDeveloperMode"

namespace
{
	int32 ParseAmount(const FString& Text)
	{
		int64 Amount = 0;
		for (TCHAR Character : Text)
		{
			if (Character < '0' || Character > '9') return 0;
			Amount = Amount * 10 + (Character - '0');
			if (Amount > MAX_int32) return 0;
		}
		return static_cast<int32>(Amount);
	}
}

void UASDeveloperItemEntryWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	ItemButton->OnClicked.AddUniqueDynamic(this, &ThisClass::SelectItem);
}

void UASDeveloperItemEntryWidget::SetItem(const FText& Label, FSimpleDelegate InOnSelected)
{
	ItemNameText->SetText(Label);
	OnSelected = MoveTemp(InOnSelected);
}

void UASDeveloperItemEntryWidget::SelectItem()
{
	OnSelected.ExecuteIfBound();
}

UASDeveloperMenuWidget::UASDeveloperMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
}

void UASDeveloperMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	GodButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleGod);
	if (ShowAllCampsButton) ShowAllCampsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleShowAllCamps);
	if (ShowAllChestsButton) ShowAllChestsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleShowAllChests);
	FixedExpButton->OnClicked.AddUniqueDynamic(this, &ThisClass::GrantFixedExp);
	CustomExpButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenExperienceInput);
	KillSelfButton->OnClicked.AddUniqueDynamic(this, &ThisClass::KillSelf);
	GiveWeaponButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenWeapons);
	GiveItemButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenItems);
	SkipPhaseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::SkipPhase);
	KillBossButton->OnClicked.AddUniqueDynamic(this, &ThisClass::KillBoss);
	ConfirmAmountButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ConfirmAmount);
	BackButton->OnClicked.AddUniqueDynamic(this, &ThisClass::GoBack);
	if (SkillUpgradeUnlockButton) SkillUpgradeUnlockButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockSkillUpgrade);
	if (SkillUpgradeUnlockAllButton) SkillUpgradeUnlockAllButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockAllSkillUpgrades);
	if (SkillUpgradeUnlockQButton) SkillUpgradeUnlockQButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockSkillUpgradeQ);
	if (SkillUpgradeUnlockWButton) SkillUpgradeUnlockWButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockSkillUpgradeW);
	if (SkillUpgradeUnlockEButton) SkillUpgradeUnlockEButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockSkillUpgradeE);
	if (SkillUpgradeUnlockRButton) SkillUpgradeUnlockRButton->OnClicked.AddUniqueDynamic(this, &ThisClass::UnlockSkillUpgradeR);
	if (SkillNoCostButton) SkillNoCostButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleSkillNoCost);
	if (SkillNoCooldownButton) SkillNoCooldownButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleSkillNoCooldown);

	bool bHasZoneEventControls = false;
#if !UE_BUILD_SHIPPING
	bHasZoneEventControls = ZoneEventSection && OpenZoneEventPopupButton && StopCurrentZoneEventsButton && ZoneEventResultText
		&& ZoneEventPopup && ZoneEventPopupList && ZoneEventPopupStatusText && ZoneEventPopupCloseButton;

	using FFields = UASDeveloperZoneEventViewModel::FFieldNotificationClassDescriptor;
	using FDelegate = INotifyFieldValueChanged::FFieldValueChangedDelegate;
	if (bHasZoneEventControls || SpawnRingButton)
	{
		ZoneEventViewModel = NewObject<UASDeveloperZoneEventViewModel>(this);
		ZoneEventViewModel->Initialize(GetOwningPlayer());

		if (SpawnRingButton) SpawnRingButton->OnClicked.AddUniqueDynamic(this, &ThisClass::ToggleSpawnRing);
		if (SpawnRingStatusText)
		{
			ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::SpawnRingStatusText, FDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { SpawnRingStatusText->SetText(ZoneEventViewModel->GetSpawnRingStatusText()); }));
		}
	}

	if (bHasZoneEventControls)
	{
		if (PingTeleportStatusText)
		{
			ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::PingTeleportStatusText, FDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { PingTeleportStatusText->SetText(ZoneEventViewModel->GetPingTeleportStatusText()); }));
		}
		if (PingTeleportButton) PingTeleportButton->OnClicked.AddUniqueDynamic(this, &ThisClass::TogglePingTeleport);
		ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::Entries, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderZoneEventEntries(); }));
		ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::bPickerOpen, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderZoneEventPopup(); }));
		ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::StatusText, FDelegate::CreateWeakLambda(this,
			[this](UObject*, UE::FieldNotification::FFieldId) { RenderZoneEventStatus(); }));

		if (ZoneEventPopupTitle)
		{
			ZoneEventViewModel->AddFieldValueChangedDelegate(FFields::PickerTitle, FDelegate::CreateWeakLambda(this,
				[this](UObject*, UE::FieldNotification::FFieldId) { ZoneEventPopupTitle->SetText(ZoneEventViewModel->GetPickerTitle()); }));
		}

		OpenZoneEventPopupButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenZoneEventPopup);
		if (OpenZoneDangerPopupButton)
		{
			OpenZoneDangerPopupButton->OnClicked.AddUniqueDynamic(this, &ThisClass::OpenZoneDangerPopup);
		}
		ZoneEventPopupCloseButton->OnClicked.AddUniqueDynamic(this, &ThisClass::CloseZoneEventPopup);
		StopCurrentZoneEventsButton->OnClicked.AddUniqueDynamic(this, &ThisClass::StopZoneEvents);
	}
#endif
	if (ZoneEventPopup)
	{
		ZoneEventPopup->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ZoneEventSection && !bHasZoneEventControls)
	{
		ZoneEventSection->SetVisibility(ESlateVisibility::Collapsed);
	}

	ShowCommands();
}

void UASDeveloperMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshGodStatus();
	RefreshMarkerToggleStatuses();
	RefreshSkillCheatStatuses();
	if (ZoneEventViewModel) ZoneEventViewModel->Refresh();
}

void UASDeveloperMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (Page == EPage::Commands)
	{
		RefreshGodStatus();
		RefreshMarkerToggleStatuses();
		RefreshSkillCheatStatuses();
		if (ZoneEventViewModel) ZoneEventViewModel->Refresh();
	}
}

UASCheatManager* UASDeveloperMenuWidget::GetCheats() const
{
	APlayerController* Player = GetOwningPlayer();
	return Player ? Cast<UASCheatManager>(Player->CheatManager) : nullptr;
}

void UASDeveloperMenuWidget::RefreshGodStatus()
{
	const AASPlayerCharacter* Character = GetOwningPlayerPawn<AASPlayerCharacter>();
	const UAbilitySystemComponent* Abilities = Character ? Character->GetAbilitySystemComponent() : nullptr;
	const FText Status = Abilities
		? (Abilities->GetTagCount(ASGameplayTags::State_Invulnerable_Debug) > 0
			? LOCTEXT("GodOn", "ON") : LOCTEXT("GodOff", "OFF"))
		: LOCTEXT("GodUnavailable", "확인 불가");
	if (!GodStatusText->GetText().EqualTo(Status)) GodStatusText->SetText(Status);
}

void UASDeveloperMenuWidget::ToggleGod()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugGod();
	RefreshGodStatus();
}

void UASDeveloperMenuWidget::RefreshSkillCheatStatuses()
{
	if (!SkillNoCostStatusText && !SkillNoCooldownStatusText) return;

	//치트 태그는 서버가 붙이고 클라이언트에 복제되므로 클라이언트에서도 바로 확인 가능
	const AASPlayerCharacter* Character = GetOwningPlayerPawn<AASPlayerCharacter>();
	const UAbilitySystemComponent* Abilities = Character ? Character->GetAbilitySystemComponent() : nullptr;
	const auto Refresh = [Abilities](UTextBlock* StatusText, const FGameplayTag& Tag)
	{
		if (!StatusText) return;
		const FText Status = Abilities
			? (Abilities->GetTagCount(Tag) > 0 ? LOCTEXT("SkillCheatOn", "ON") : LOCTEXT("SkillCheatOff", "OFF"))
			: LOCTEXT("SkillCheatUnavailable", "확인 불가");
		if (!StatusText->GetText().EqualTo(Status)) StatusText->SetText(Status);
	};
	Refresh(SkillNoCostStatusText, ASGameplayTags::Cheat_Skill_NoCost);
	Refresh(SkillNoCooldownStatusText, ASGameplayTags::Cheat_Skill_NoCooldown);
}

void UASDeveloperMenuWidget::UnlockSkillUpgrade()
{
	//아직 안 연 가장 앞 강화 단계
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlock();
}

void UASDeveloperMenuWidget::UnlockAllSkillUpgrades()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlockAll();
}

//슬롯별: 그 스킬의 아직 안 연 가장 앞 단계
void UASDeveloperMenuWidget::UnlockSkillUpgradeQ()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlockSlot(TEXT("Q"));
}

void UASDeveloperMenuWidget::UnlockSkillUpgradeW()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlockSlot(TEXT("W"));
}

void UASDeveloperMenuWidget::UnlockSkillUpgradeE()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlockSlot(TEXT("E"));
}

void UASDeveloperMenuWidget::UnlockSkillUpgradeR()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillUpgradeUnlockSlot(TEXT("R"));
}

void UASDeveloperMenuWidget::ToggleSkillNoCost()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillNoCost();
}

void UASDeveloperMenuWidget::ToggleSkillNoCooldown()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkillNoCooldown();
}

void UASDeveloperMenuWidget::ToggleSpawnRing()
{
	if (ZoneEventViewModel) ZoneEventViewModel->ToggleSpawnRing();
}

void UASDeveloperMenuWidget::TogglePingTeleport()
{
	if (ZoneEventViewModel) ZoneEventViewModel->TogglePingTeleport();
}

void UASDeveloperMenuWidget::RefreshMarkerToggleStatuses()
{
	if (!ShowAllCampsStatusText && !ShowAllChestsStatusText) return;

	const UASMapViewModelSubsystem* Map = UASMapViewModelSubsystem::Get(this);
	if (ShowAllCampsStatusText)
	{
		const FText Status = Map && Map->AreAllCampMarkersShown() ? LOCTEXT("ShowAllCampsOn", "ON") : LOCTEXT("ShowAllCampsOff", "OFF");
		if (!ShowAllCampsStatusText->GetText().EqualTo(Status)) ShowAllCampsStatusText->SetText(Status);
	}
	if (ShowAllChestsStatusText)
	{
		const FText Status = Map && Map->AreAllLootChestMarkersShown() ? LOCTEXT("ShowAllChestsOn", "ON") : LOCTEXT("ShowAllChestsOff", "OFF");
		if (!ShowAllChestsStatusText->GetText().EqualTo(Status)) ShowAllChestsStatusText->SetText(Status);
	}
}

void UASDeveloperMenuWidget::ToggleShowAllCamps()
{
	if (UASMapViewModelSubsystem* Map = UASMapViewModelSubsystem::Get(this))
	{
		Map->SetShowAllCampMarkers(!Map->AreAllCampMarkersShown());
	}
	RefreshMarkerToggleStatuses();
}

void UASDeveloperMenuWidget::ToggleShowAllChests()
{
	if (UASMapViewModelSubsystem* Map = UASMapViewModelSubsystem::Get(this))
	{
		Map->SetShowAllLootChestMarkers(!Map->AreAllLootChestMarkersShown());
	}
	RefreshMarkerToggleStatuses();
}

void UASDeveloperMenuWidget::GrantFixedExp()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugAddExp(1000);
}

void UASDeveloperMenuWidget::KillSelf()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugKillSelf();
}

void UASDeveloperMenuWidget::SkipPhase()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugSkipPhase();
}

void UASDeveloperMenuWidget::KillBoss()
{
	if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugKillBoss();
}

void UASDeveloperMenuWidget::OpenZoneEventPopup()
{
	ZoneEventViewModel->OpenPicker(UASDeveloperZoneEventViewModel::EPickerMode::Events);
}

void UASDeveloperMenuWidget::OpenZoneDangerPopup()
{
	ZoneEventViewModel->OpenPicker(UASDeveloperZoneEventViewModel::EPickerMode::Danger);
}

void UASDeveloperMenuWidget::CloseZoneEventPopup()
{
	ZoneEventViewModel->ClosePicker();
}

void UASDeveloperMenuWidget::StopZoneEvents()
{
	ZoneEventViewModel->StopEvents();
}

void UASDeveloperMenuWidget::RenderZoneEventEntries()
{
	ZoneEventPopupList->ClearChildren();
	const TSubclassOf<UASDeveloperItemEntryWidget> EntryClass = GetDefault<UASFrontendSettings>()->DeveloperItemEntryWidgetClass.LoadSynchronous();
	if (!EntryClass) return;

	for (const FASDeveloperZoneEventEntry& Choice : ZoneEventViewModel->GetEntries())
	{
		if (UASDeveloperItemEntryWidget* Entry = CreateWidget<UASDeveloperItemEntryWidget>(this, EntryClass))
		{
			Entry->SetItem(Choice.Label, FSimpleDelegate::CreateUObject(
				ZoneEventViewModel.Get(), &UASDeveloperZoneEventViewModel::SelectEntry, Choice.EventId, Choice.DangerLevel));
			ZoneEventPopupList->AddChild(Entry);
		}
	}
}

void UASDeveloperMenuWidget::RenderZoneEventPopup()
{
	const bool bOpen = ZoneEventViewModel->IsPickerOpen();
	ZoneEventPopup->SetVisibility(bOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	DeveloperPages->SetIsEnabled(!bOpen);
	BackButton->SetIsEnabled(!bOpen);

	if (bOpen)
	{
		ZoneEventPopupList->ScrollToStart();
		ZoneEventPopupCloseButton->SetFocus();
	}
	else if (ZoneEventViewModel->IsDangerPicker() && OpenZoneDangerPopupButton)
	{
		OpenZoneDangerPopupButton->SetFocus();
	}
	else
	{
		OpenZoneEventPopupButton->SetFocus();
	}
}

void UASDeveloperMenuWidget::RenderZoneEventStatus()
{
	const FText& Status = ZoneEventViewModel->GetStatusText();
	const ESlateVisibility StatusVisibility = Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible;
	for (UTextBlock* Text : { ZoneEventResultText.Get(), ZoneEventPopupStatusText.Get() })
	{
		Text->SetText(Status);
		Text->SetVisibility(StatusVisibility);
	}
}

void UASDeveloperMenuWidget::OpenWeapons()
{
	ShowItemList(true);
}

void UASDeveloperMenuWidget::OpenItems()
{
	ShowItemList(false);
}

void UASDeveloperMenuWidget::OpenExperienceInput()
{
	ShowAmountInput(NAME_None, FText::GetEmpty());
}

void UASDeveloperMenuWidget::ShowCommands()
{
	Page = EPage::Commands;
	DeveloperPages->SetActiveWidget(CommandsPage);
	RefreshGodStatus();
	RefreshMarkerToggleStatuses();
	RefreshSkillCheatStatuses();
	if (ZoneEventViewModel) ZoneEventViewModel->Refresh();
}

void UASDeveloperMenuWidget::ShowItemList(bool bWeapons)
{
	Page = bWeapons ? EPage::Weapons : EPage::Items;
	ItemPickerTitle->SetText(bWeapons ? LOCTEXT("WeaponList", "지급할 무기 선택") : LOCTEXT("ItemList", "지급할 아이템 선택"));
	ItemList->ClearChildren();

	const TSubclassOf<UASDeveloperItemEntryWidget> EntryClass = GetDefault<UASFrontendSettings>()->DeveloperItemEntryWidgetClass.LoadSynchronous();
	if (EntryClass)
	{
		for (const FASCheatItem& Item : UASCheatManager::GetGrantableItems(bWeapons))
		{
			if (UASDeveloperItemEntryWidget* Entry = CreateWidget<UASDeveloperItemEntryWidget>(this, EntryClass))
			{
				Entry->SetItem(Item.DisplayName, FSimpleDelegate::CreateUObject(this, &ThisClass::SelectItem, Item.Name, Item.DisplayName));
				ItemList->AddChild(Entry);
			}
		}
	}
	EmptyItemListText->SetVisibility(ItemList->HasAnyChildren() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	DeveloperPages->SetActiveWidget(ItemPickerPage);
	ItemList->ScrollToStart();
	SetFocus();
}

void UASDeveloperMenuWidget::SelectItem(FName ItemName, FText ItemLabel)
{
	if (Page == EPage::Weapons)
	{
		if (UASCheatManager* Cheats = GetCheats()) Cheats->DebugGiveWeapon(ItemName);
	}
	else if (Page == EPage::Items)
	{
		ShowAmountInput(ItemName, ItemLabel);
	}
}

void UASDeveloperMenuWidget::ShowAmountInput(FName ItemName, const FText& ItemLabel)
{
	PendingItemName = ItemName;
	const bool bExperience = ItemName.IsNone();
	Page = bExperience ? EPage::ExperienceAmount : EPage::ItemAmount;
	AmountTitle->SetText(bExperience ? LOCTEXT("ExperienceTitle", "지급할 경험치 입력")
		: FText::Format(LOCTEXT("QuantityTitle", "{0} 수량 입력"), ItemLabel));
	AmountInput->SetText(FText::GetEmpty());
	AmountErrorText->SetText(FText::GetEmpty());
	DeveloperPages->SetActiveWidget(AmountPage);
	AmountInput->SetFocus();
}

void UASDeveloperMenuWidget::ConfirmAmount()
{
	if (Page != EPage::ExperienceAmount && Page != EPage::ItemAmount) return;

	const int32 Amount = ParseAmount(AmountInput->GetText().ToString().TrimStartAndEnd());
	if (Amount == 0)
	{
		AmountErrorText->SetText(LOCTEXT("AmountError", "1부터 2,147,483,647 사이의 정수를 입력하세요."));
		return;
	}
	if (UASCheatManager* Cheats = GetCheats())
	{
		if (Page == EPage::ExperienceAmount) Cheats->DebugAddExp(Amount);
		else Cheats->DebugGiveItem(PendingItemName, Amount);
		GoBack();
	}
}

void UASDeveloperMenuWidget::GoBack()
{
	if (ZoneEventViewModel && ZoneEventViewModel->ClosePicker()) return;

	switch (Page)
	{
	case EPage::Commands:
		OnBackRequested.ExecuteIfBound();
		break;
	case EPage::ItemAmount:
		Page = EPage::Items;
		DeveloperPages->SetActiveWidget(ItemPickerPage);
		SetFocus();
		break;
	default:
		ShowCommands();
		SetFocus();
		break;
	}
}

#undef LOCTEXT_NAMESPACE
