#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "Items/UI/ViewModels/ASPlayerMenuTypes.h"
#include "ASFrontendSettings.generated.h"

class UUserWidget;
class UDataTable;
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
class UASLeaveRoomConfirmationWidget;
class UASLobbyCharacterEntryWidget;
class UASSettingsWidget;
class UASDeveloperMenuWidget;
class UASDeveloperItemEntryWidget;
class UASKeyBindingsWidget;
class UASKeyBindingRowWidget;
class UASBossHealthBarWidget;
class UASResultWidget;
class UASRunModuleRewardWidget;
class UASModuleTooltipWidget;
class UASEncyclopediaWidget;
class USoundBase;
class UASAmmoCatalog;

UENUM(BlueprintType)
enum class EASMenuShortcut : uint8 { ToggleModules, ActivateModule, ToggleCrafting, ToggleQuestJournal, CraftSelectedRecipe, ToggleEncyclopedia };

struct FASMenuShortcutDefinition
{
 EASMenuShortcut Shortcut;
 FString SaveId;
 FText Label;
};

/** 키 바인딩 화면에 표시할 동작 이름. Action 은 입력 액션 에셋 이름에서 IA_ 를 뺀 값이다. */
USTRUCT()
struct FASKeyBindingLabel
{
 GENERATED_BODY()
 UPROPERTY(Config, EditAnywhere) FName Action;
 UPROPERTY(Config, EditAnywhere) FText Label;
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
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASLeaveRoomConfirmationWidget> LeaveRoomConfirmationWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASLobbyPartyHUDWidget> PartyHUDWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASMatchmakingWindowWidget> MatchmakingWindowClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASModuleMenuWidget> ModuleMenuWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASEncyclopediaWidget> EncyclopediaWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingWidget> CraftingWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingEntryWidget> CraftingRecipeEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Crafting") TSoftClassPtr<UASCraftingEntryWidget> CraftingMaterialEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Inventory") TSoftClassPtr<UASInventorySlotWidget> InventorySlotWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Inventory") TSoftObjectPtr<UASAmmoCatalog> AmmoCatalog;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Inventory") TSoftClassPtr<UASLootEntryWidget> LootEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Quests") TSoftClassPtr<UASQuestEntryWidget> QuestEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Quests") TSoftClassPtr<UASQuestDialogueWidget> QuestDialogueWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Lobby") TSoftClassPtr<UASLobbyPartyMemberWidget> PartyMemberWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Lobby") TSoftClassPtr<UASLobbyCharacterEntryWidget> CharacterEntryWidgetClass;
 /** 방 코드 복사 후 "복사했습니다" 문구를 보여주는 시간. */
 UPROPERTY(Config, EditAnywhere, Category="Lobby", meta=(Units="s", ClampMin="0.5", ClampMax="10.0", ToolTip="방 코드 복사 버튼을 누른 뒤 복사 완료 문구가 화면에 남아 있는 시간(초)."))
 float RoomCodeCopyFeedbackSeconds = 2.f;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASSettingsWidget> SettingsWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Developer Mode") TSoftClassPtr<UASDeveloperMenuWidget> DeveloperMenuWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Developer Mode") TSoftClassPtr<UASDeveloperItemEntryWidget> DeveloperItemEntryWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Settings") TSoftClassPtr<UASKeyBindingsWidget> KeyBindingsWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|Settings") TSoftClassPtr<UASKeyBindingRowWidget> KeyBindingRowWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|HUD") TSoftClassPtr<UASBossHealthBarWidget> BossHealthBarWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets|HUD", meta=(RequiredAssetDataTags="RowStructure=/Script/ApocalypseSurvival.ASStatusEffectIconRow")) TSoftObjectPtr<UDataTable> StatusEffectIconTable;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASResultWidget> ResultWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASRunModuleRewardWidget> ResultModuleEntryClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASModuleTooltipWidget> ModuleTooltipWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 ResultWindowZOrder = 100;
 /** 결과창이 뜨는 동안 게임 효과음(SC_SFX)에 곱하는 배율. 0이면 무음, 1이면 낮추지 않는다. 사망 효과음 등 결과창 뒤에서 남는 소리를 줄인다. */
 UPROPERTY(Config, EditAnywhere, Category="Audio", meta=(ClampMin="0.0", ClampMax="1.0", UIMin="0.0", UIMax="1.0")) float ResultSfxVolumeScale = 0.0f;
 /** 결과창이 뜰 때 효과음을 낮추는 데 걸리는 시간. */
 UPROPERTY(Config, EditAnywhere, Category="Audio", meta=(ClampMin="0.0", ClampMax="5.0", UIMin="0.0", UIMax="5.0", Units="s")) float ResultSfxFadeSeconds = 1.0f;
 UPROPERTY(Config, EditAnywhere, Category="Audio") TSoftObjectPtr<USoundBase> MainMenuMusic;
 UPROPERTY(Config, EditAnywhere, Category="Maps") TSoftObjectPtr<UWorld> PrivateLobbyMap;
 UPROPERTY(Config, EditAnywhere, Category="Maps") TSoftObjectPtr<UWorld> LobbyMap;
 UPROPERTY(Config, EditAnywhere, Category="Characters") TSoftObjectPtr<UASCharacterRoster> CharacterRoster;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleMenuKey = EKeys::U;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleActionKey = EKeys::F;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey CraftingMenuKey = EKeys::C;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey QuestJournalKey = EKeys::L;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey EncyclopediaKey = EKeys::Semicolon;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey CraftActionKey = EKeys::F;
 UPROPERTY(Config, EditAnywhere, Category="Input", meta=(TitleProperty="Action")) TArray<FASKeyBindingLabel> KeyBindingLabels;
 /** 설정된 표시 이름. 없으면 빈 텍스트. */
 FText FindKeyBindingLabel(FName Action) const;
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
   case EASMenuShortcut::ToggleEncyclopedia: return EncyclopediaKey;
   default: return FKey();
  }
 }
};
