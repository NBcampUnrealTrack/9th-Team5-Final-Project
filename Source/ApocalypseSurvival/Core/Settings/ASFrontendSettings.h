#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "Items/UI/ViewModels/ASPlayerMenuTypes.h"
#include "ASFrontendSettings.generated.h"

class UUserWidget;
class UASModuleMenuWidget;
class UASMatchmakingWindowWidget;
class UASCharacterRoster;
class UASLobbyPartyHUDWidget;
class UASCraftingWidget;
class UASCraftingEntryWidget;
class UASInventorySlotWidget;
class UASLootEntryWidget;
class UASQuestEntryWidget;
class UASQuestDialogueWidget;
class UASLobbyPartyMemberWidget;
class UASLobbyCharacterEntryWidget;
class UASSettingsWidget;
class UASDeveloperMenuWidget;
class UASDeveloperItemEntryWidget;
class UASResultWidget;
class UASRunModuleRewardWidget;
class UASModuleTooltipWidget;

UENUM(BlueprintType)
enum class EASMenuShortcut : uint8 { ToggleModules, ActivateModule, ToggleCrafting, ToggleQuestJournal, CraftSelectedRecipe };

struct FASMenuShortcutDefinition
{
 EASMenuShortcut Shortcut;
 FString SaveId;
 FText Label;
};

/** Project Settings > Game > Frontend. Asset defaults are configured in DefaultGame.ini. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Frontend"))
class APOCALYPSESURVIVAL_API UASFrontendSettings : public UDeveloperSettings
{
 GENERATED_BODY()
public:
 UPROPERTY(Config, EditAnywhere, Category="Navigation", meta=(TitleProperty="Tab")) TArray<FASPlayerMenuTabDefinition> PlayerMenuTabs;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UUserWidget> RoomBrowserWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UUserWidget> RoomLobbyWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASLobbyPartyHUDWidget> PartyHUDWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASMatchmakingWindowWidget> MatchmakingWindowClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASModuleMenuWidget> ModuleMenuWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingWidget> CraftingWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingEntryWidget> CraftingRecipeEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingEntryWidget> CraftingMaterialEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Inventory") TSoftClassPtr<UASInventorySlotWidget> InventorySlotWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Inventory") TSoftClassPtr<UASLootEntryWidget> LootEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Quests") TSoftClassPtr<UASQuestEntryWidget> QuestEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Quests") TSoftClassPtr<UASQuestDialogueWidget> QuestDialogueWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Lobby") TSoftClassPtr<UASLobbyPartyMemberWidget> PartyMemberWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Lobby") TSoftClassPtr<UASLobbyCharacterEntryWidget> CharacterEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASSettingsWidget> SettingsWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Developer Mode") TSoftClassPtr<UASDeveloperMenuWidget> DeveloperMenuWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Developer Mode") TSoftClassPtr<UASDeveloperItemEntryWidget> DeveloperItemEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASResultWidget> ResultWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASRunModuleRewardWidget> ResultModuleEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASModuleTooltipWidget> ModuleTooltipWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 ResultWindowZOrder = 100;
 UPROPERTY(Config, EditAnywhere, Category="Maps") TSoftObjectPtr<UWorld> PrivateLobbyMap;
 UPROPERTY(Config, EditAnywhere, Category="Maps") TSoftObjectPtr<UWorld> LobbyMap;
 UPROPERTY(Config, EditAnywhere, Category="Characters") TSoftObjectPtr<UASCharacterRoster> CharacterRoster;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleMenuKey = EKeys::U;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleActionKey = EKeys::F;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey CraftingMenuKey = EKeys::C;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey QuestJournalKey = EKeys::L;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey CraftActionKey = EKeys::F;
 static TConstArrayView<FASMenuShortcutDefinition> GetMenuShortcuts();
 static bool ShortcutsConflict(EASMenuShortcut A, EASMenuShortcut B);
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 LobbyWindowZOrder = 40;
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 ModuleWindowZOrder = 60;
 FKey GetShortcutDefault(EASMenuShortcut Shortcut) const
 {
  switch (Shortcut)
  {
   case EASMenuShortcut::ToggleModules: return ModuleMenuKey;
   case EASMenuShortcut::ActivateModule: return ModuleActionKey;
   case EASMenuShortcut::ToggleCrafting: return CraftingMenuKey;
   case EASMenuShortcut::ToggleQuestJournal: return QuestJournalKey;
   case EASMenuShortcut::CraftSelectedRecipe: return CraftActionKey;
   default: return FKey();
  }
 }
};
