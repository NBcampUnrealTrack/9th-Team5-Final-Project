#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "ASFrontendSettings.generated.h"

class UUserWidget;
class UASModuleMenuWidget;
class UASMatchmakingWindowWidget;
class UASCharacterRoster;
class UASLobbyPartyHUDWidget;

UENUM(BlueprintType)
enum class EASMenuShortcut : uint8 { ToggleModules, ActivateModule, ToggleCrafting };

/** Project Settings > Game > Frontend. Asset defaults are configured in DefaultGame.ini. */
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Frontend"))
class APOCALYPSESURVIVAL_API UASFrontendSettings : public UDeveloperSettings
{
 GENERATED_BODY()
public:
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UUserWidget> RoomBrowserWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UUserWidget> RoomLobbyWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASLobbyPartyHUDWidget> PartyHUDWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASMatchmakingWindowWidget> MatchmakingWindowClass;
 UPROPERTY(Config, EditAnywhere, Category="Widgets") TSoftClassPtr<UASModuleMenuWidget> ModuleMenuWidgetClass;
 UPROPERTY(Config, EditAnywhere, Category="Characters") TSoftObjectPtr<UASCharacterRoster> CharacterRoster;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleMenuKey = EKeys::U;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey ModuleActionKey = EKeys::F;
 UPROPERTY(Config, EditAnywhere, Category="Input") FKey CraftingMenuKey = EKeys::C;
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 LobbyWindowZOrder = 40;
 UPROPERTY(Config, EditAnywhere, Category="Layers") int32 ModuleWindowZOrder = 60;
 FKey GetShortcutDefault(EASMenuShortcut Shortcut) const
 {
  switch (Shortcut)
  {
   case EASMenuShortcut::ToggleModules: return ModuleMenuKey;
   case EASMenuShortcut::ActivateModule: return ModuleActionKey;
   case EASMenuShortcut::ToggleCrafting: return CraftingMenuKey;
   default: return FKey();
  }
 }
};
