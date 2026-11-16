#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Modules/Persistence/ASPlayerProfileComponent.h"
#include "Modules/UI/ViewModels/ASModuleMenuViewModel.h"
#include "Modules/ASModuleComponent.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/UI/ASModuleMenuWidget.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Widgets/SWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleAutoSlotTest,"ApocalypseSurvival.UI.Modules.AutoSlotEquip",
 EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASModuleAutoSlotTest::RunTest(const FString& Parameters)
{
 UWorld* World=nullptr;
 for(const FWorldContext& Context:GEngine->GetWorldContexts())
  if(Context.WorldType==EWorldType::Game && Context.World() && AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())){World=Context.World();break;}
 if(!TestNotNull(TEXT("Private lobby world"),World))return false;
 const auto* Settings=GetDefault<UASModuleSettings>();
 if(!TestTrue(TEXT("Equipment test uses an isolated profile"),Settings->SaveSlotPrefix.StartsWith(TEXT("ModuleArtUITest"))))return false;
 auto* Player=World->GetFirstPlayerController();
 auto* Collection=UASModuleCollectionSubsystem::Get(Player);
 auto* Profile=Player && Player->PlayerState?Player->PlayerState->FindComponentByClass<UASPlayerProfileComponent>():nullptr;
 auto* Applied=Player && Player->PlayerState?Player->PlayerState->FindComponentByClass<UASModuleComponent>():nullptr;
 if(!Collection || !Profile || !Applied)return false;
 const auto Original=Collection->GetEquippedModules();
 auto* Lobby=World->GetGameState<AASLobbyGameState>();
 const auto OriginalPhase=Lobby->LobbyPhase;
 auto* UI=Player->GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>();
 auto* Model=NewObject<UASModuleMenuViewModel>();
 ON_SCOPE_EXIT
 {
  Model->Shutdown();
  UI->CloseAllScreens();
  Lobby->LobbyPhase=OriginalPhase;
  FString CleanupError;
  for(int32 Index=0;Index<Settings->GetSlotCount();++Index)Profile->RequestEquipModule(Index,FGuid(),CleanupError);
  for(int32 Index=0;Index<Original.Num();++Index)
   if(!Original[Index].IsEmpty())Profile->RequestEquipModule(Index,Original[Index].InstanceId,CleanupError);
 };
 FString Error;
 for(int32 Index=0;Index<Settings->GetSlotCount();++Index)TestTrue(TEXT("Clear isolated test slots"),Profile->RequestEquipModule(Index,FGuid(),Error));
 TArray<FASModuleInstanceData> Rewards;
 for(const TCHAR* Id:{TEXT("OutputAmplifier"),TEXT("BioArmor"),TEXT("AetherCapacitor"),TEXT("MobilityAssist"),TEXT("MobilityAssist"),TEXT("AttackPowerModule"),TEXT("BioArmor"),TEXT("AuxiliaryPower")})
 {
  FASModuleInstanceData Instance;Instance.ModuleId=Id;
  Instance.InstanceId=FGuid::NewDeterministicGuid(FString::Printf(TEXT("AutoSlotTest.%s.%d"),Id,Rewards.Num()));
  TestTrue(TEXT("Grant isolated test module"),Collection->GrantModuleInstance(Instance,Error));Rewards.Add(Instance);
 }
 Model->Initialize(Player);
 const auto Equip=[this,Model,&Rewards](int32 RewardIndex)
 {
  Model->SelectModule(Rewards[RewardIndex].InstanceId);
  TestTrue(TEXT("Selected module can be equipped"),Model->Presentation.bCanEquip);
  Model->EquipSelectedModule();
 };
 // Rule 2: honor an explicitly selected empty slot, even if earlier slots are empty.
 Model->SelectSlot(2);Equip(0);
 auto Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Empty selected slot is used directly"),Loadout[2].InstanceId==Rewards[0].InstanceId && Loadout[0].IsEmpty() && Loadout[1].IsEmpty());
 const auto Reject=[this,Model,Collection,&Rewards](int32 RewardIndex)
 {
  const auto Before=Collection->GetEquippedModules();
  Model->SelectModule(Rewards[RewardIndex].InstanceId);
  TestFalse(TEXT("Same type in another slot blocks equip"),Model->Presentation.bCanEquip);
  Model->ActivateSelection();
  TestTrue(TEXT("Rejected equip preserves every slot"),Collection->GetEquippedModules()==Before);
 };
 Model->SelectSlot(0);Reject(5);
 Model->SelectSlot(2);Equip(5);
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Attack module replaces amplifier as the same type, preserving empty slots"),Loadout[2].InstanceId==Rewards[5].InstanceId && Loadout[0].IsEmpty() && Loadout[1].IsEmpty());
 Model->SelectSlot(0);Reject(0);
 Model->SelectSlot(2);Equip(0);
 Model->SelectSlot(1);Equip(1);
 // Rule 3: different type in a filled selection goes to an empty slot.
 Model->SelectSlot(2);Model->SelectModule(Rewards[2].InstanceId);
 TestTrue(TEXT("Button shows actual free destination"),Model->Presentation.EquipLabel.ToString().Contains(TEXT("슬롯 1")));
 Model->ActivateSelection();
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Different type fills empty slot without replacing selection"),Loadout[0].InstanceId==Rewards[2].InstanceId && Loadout[1].InstanceId==Rewards[1].InstanceId && Loadout[2].InstanceId==Rewards[0].InstanceId);
 // Rule 5: replace the selected slot only when full and compatible with all other slots.
 Model->SelectSlot(2);Equip(3);
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Full loadout replaces exactly the selected slot"),Loadout[2].InstanceId==Rewards[3].InstanceId && Loadout[0].InstanceId==Rewards[2].InstanceId && Loadout[1].InstanceId==Rewards[1].InstanceId);
 Model->SelectSlot(2);Reject(6);
 Model->SelectSlot(0);Model->Unequip();
 // Rule 4: same type in selected slot replaces it before considering empty slots.
 Model->SelectSlot(2);Equip(4);
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Same type replaces selected slot even with an empty slot"),Loadout[2].InstanceId==Rewards[4].InstanceId && Loadout[0].IsEmpty());
 Model->SelectSlot(2);Reject(6);
 Model->SelectSlot(0);Reject(6);
 Model->SelectSlot(1);Equip(6);
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Only selected same-type slot is replaced"),Loadout[1].InstanceId==Rewards[6].InstanceId && Loadout[0].IsEmpty() && Loadout[2].InstanceId==Rewards[4].InstanceId);
 Model->SelectSlot(0);Equip(7);
 Model->SelectSlot(1);Equip(2);
 Loadout=Collection->GetEquippedModules();
 TestTrue(TEXT("Full replacement with an unrepresented type is allowed"),Loadout[1].InstanceId==Rewards[2].InstanceId && Loadout[0].InstanceId==Rewards[7].InstanceId && Loadout[2].InstanceId==Rewards[4].InstanceId);
 Model->SelectModule(Rewards[2].InstanceId);
 TestFalse(TEXT("Already equipped module cannot be added twice"),Model->Presentation.bCanEquip);
 Model->ActivateSelection();
 TestTrue(TEXT("Repeated equip leaves loadout unchanged"),Collection->GetEquippedModules()==Loadout);
 // Use the actual Widget Blueprint F-key path, not just a direct ViewModel mutation.
 Player->GetLocalPlayer()->GetSubsystem<UASModuleMenuSubsystem>()->ToggleModuleMenu();
 auto* Menu=Cast<UASModuleMenuWidget>(UI->GetScreen(TEXT("ModuleMenu")));
 if(TestNotNull(TEXT("Module window for F shortcut"),Menu))
 {
  auto* WindowModel=Menu->GetViewModel();
  WindowModel->SelectSlot(2);
  TestTrue(TEXT("Equipped slot advertises F unequip"),WindowModel->Presentation.bCanEquip && WindowModel->Presentation.EquipLabel.ToString().Contains(TEXT("해제")));
  TestTrue(TEXT("F unequip is handled by the menu"),Menu->TakeWidget()->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::F,FModifierKeysState(),0,false,0,0)).IsEventHandled());
  Loadout=Collection->GetEquippedModules();
  TestTrue(TEXT("F removes only the clicked equipped slot"),Loadout[2].IsEmpty() && Loadout[0].InstanceId==Rewards[7].InstanceId && Loadout[1].InstanceId==Rewards[2].InstanceId);
  Menu->TakeWidget()->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::F,FModifierKeysState(),0,true,0,0));
  TestTrue(TEXT("Held F cannot equip or unequip repeatedly"),Collection->GetEquippedModules()==Loadout);
  WindowModel->SelectSlot(2);WindowModel->SelectModule(Rewards[6].InstanceId);
  Menu->TakeWidget()->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::F,FModifierKeysState(),0,false,0,0));
  Loadout=Collection->GetEquippedModules();
  TestTrue(TEXT("F equips inventory selection into the chosen empty slot"),Loadout[2].InstanceId==Rewards[6].InstanceId);
  WindowModel->SelectSlot(1);Lobby->LobbyPhase=EASLobbyPhase::Travelling;WindowModel->Refresh();
  Menu->TakeWidget()->OnPreviewKeyDown(FGeometry(),FKeyEvent(EKeys::F,FModifierKeysState(),0,false,0,0));
  TestTrue(TEXT("F cannot unequip after departure starts"),Collection->GetEquippedModules()==Loadout);
  Lobby->LobbyPhase=OriginalPhase;
  UI->CloseAllScreens();
 }
 TestTrue(TEXT("Auto placement is confirmed through existing server validation"),Applied->GetEquippedModules()==Loadout && Profile->GetModuleSyncState()==EASModuleLoadoutSyncState::Applied);
 return true;
}
#endif
