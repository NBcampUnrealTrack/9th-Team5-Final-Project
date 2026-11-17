#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Modules/Data/ASModuleSettings.h"
#include "Modules/Persistence/ASModuleCollectionSubsystem.h"
#include "Modules/UI/ASModuleEntryWidget.h"
#include "Modules/UI/ASModuleLoadoutWidget.h"
#include "Modules/UI/ASModuleMenuSubsystem.h"
#include "Modules/UI/ASModuleMenuWidget.h"
#include "Modules/UI/ViewModels/ASModuleEntryViewModel.h"
#include "Modules/UI/ViewModels/ASModuleMenuViewModel.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleArtworkTest,"ApocalypseSurvival.UI.Modules.ImageSelection",
 EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASModuleEmptyInventoryTest,"ApocalypseSurvival.UI.Modules.EmptyInventory",
 EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASModuleEmptyInventoryTest::RunTest(const FString& Parameters)
{
 UWorld* World=nullptr;
 for(const FWorldContext& Context:GEngine->GetWorldContexts())
  if(Context.WorldType==EWorldType::Game && Context.World() && AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())){World=Context.World();break;}
 if(!TestNotNull(TEXT("Private lobby world"),World))return false;
 auto* Player=World->GetFirstPlayerController();
 auto* Local=Player?Player->GetLocalPlayer():nullptr;
 if(!TestNotNull(TEXT("Local player"),Local))return false;
 auto* Collection=Local->GetSubsystem<UASModuleCollectionSubsystem>();
 if(!TestTrue(TEXT("Run with an isolated empty module profile"),Collection->GetOwnedModules().IsEmpty()))return false;
 auto* UI=Local->GetSubsystem<UASUIManagerSubsystem>();
 auto* MenuSystem=Local->GetSubsystem<UASModuleMenuSubsystem>();
 for(int32 Pass=0;Pass<2;++Pass)
 {
  MenuSystem->ToggleModuleMenu();
  auto* Menu=Cast<UASModuleMenuWidget>(UI->GetScreen(TEXT("ModuleMenu")));
  if(!TestNotNull(TEXT("Empty module menu opens"),Menu))return false;
  auto* Grid=Cast<UPanelWidget>(Menu->GetWidgetFromName(TEXT("InventoryGrid")));
  if(TestNotNull(TEXT("Inventory grid"),Grid))
  {
   TestEqual(TEXT("Empty profile still renders the 32 placeholder cells"),Grid->GetChildrenCount(),32);
   for(auto* Child:Grid->GetAllChildren())
   {
    auto* Entry=Cast<UASModuleEntryWidget>(Child);
    TestTrue(TEXT("Placeholder has no owned instance"),Entry && Entry->GetViewModel() && !Entry->GetViewModel()->InstanceId.IsValid());
   }
  }
  MenuSystem->CloseModuleMenu();
 }
 return true;
}

bool FASModuleArtworkTest::RunTest(const FString& Parameters)
{
 UWorld* World=nullptr;
 for(const FWorldContext& Context:GEngine->GetWorldContexts())
  if(Context.WorldType==EWorldType::Game && Context.World() && AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())){World=Context.World();break;}
 if(!TestNotNull(TEXT("Private lobby world"),World))return false;
 auto* Player=World->GetFirstPlayerController();
 if(!Player || !Player->GetLocalPlayer())return false;
 auto* Local=Player->GetLocalPlayer();
 auto* Collection=Local->GetSubsystem<UASModuleCollectionSubsystem>();
 auto* Settings=GetDefault<UASModuleSettings>();
 auto* Table=Settings->ModuleBalanceTable.LoadSynchronous();
 TSet<UTexture2D*> UniqueIcons;
 TArray<FASModuleInstanceData> Samples;
 FString Error;
 const bool bPreview=FParse::Param(FCommandLine::Get(),TEXT("CaptureModuleArt"));
 if(bPreview && !TestTrue(TEXT("Preview rewards use an isolated profile"),Settings->SaveSlotPrefix.StartsWith(TEXT("ModuleArtUITest"))))return false;
 FName HealthOption;
 auto* Options=Settings->OptionBalanceTable.LoadSynchronous();
 for(const FName Id:Options->GetRowNames())
  if(const auto* Option=Settings->FindOption(Id,Error);Option && Option->Stat==EASModuleStat::MaxHealth){HealthOption=Id;break;}
 for(const FName Id:Table->GetRowNames())
 {
  const auto* Row=Settings->FindModule(Id,Error);
  if(!TestNotNull(TEXT("Valid module row"),Row))continue;
  auto* Icon=Row->Icon.LoadSynchronous();
  TestNotNull(*FString::Printf(TEXT("%s has artwork"),*Id.ToString()),Icon);
  TestTrue(TEXT("Module artwork lives under shared Resources"),Row->Icon.ToSoftObjectPath().ToString().StartsWith(TEXT("/Game/Resources/Modules/Icons/")));
  if(Icon)UniqueIcons.Add(Icon);
  FASModuleInstanceData Instance;
  Instance.ModuleId=Id;Instance.InstanceId=FGuid::NewDeterministicGuid(TEXT("ModuleArtworkTest.")+Id.ToString());
  FASModuleOptionRoll Option;Option.OptionId=HealthOption;Option.Stat=EASModuleStat::MaxHealth;Option.Value=5;
  Instance.Options.Add(Option);
  Samples.Add(Instance);
  if(bPreview)TestTrue(TEXT("Add preview reward to isolated profile"),Collection->GrantModuleInstance(Instance,Error));
 }
 TestTrue(TEXT("Multiple distinct module effect images"),UniqueIcons.Num()>=7);
 auto* Attack=Settings->FindModule(TEXT("AttackPowerModule"),Error);
 auto* Amplifier=Settings->FindModule(TEXT("OutputAmplifier"),Error);
 TestTrue(TEXT("Related attack modules share artwork"),Attack && Amplifier && Attack->Icon==Amplifier->Icon);
 auto* UI=Local->GetSubsystem<UASUIManagerSubsystem>();
 auto* MenuSystem=Local->GetSubsystem<UASModuleMenuSubsystem>();
 MenuSystem->ToggleModuleMenu();
 auto* Menu=Cast<UASModuleMenuWidget>(UI->GetScreen(TEXT("ModuleMenu")));
 if(!TestNotNull(TEXT("Module menu opens"),Menu))return false;
 auto* Grid=Cast<UPanelWidget>(Menu->GetWidgetFromName(TEXT("InventoryGrid")));
 if(!TestNotNull(TEXT("Module inventory grid"),Grid))return false;
 int32 Clicked=0;
 for(auto* Child:Grid->GetAllChildren())
 {
  auto* Entry=Cast<UASModuleEntryWidget>(Child);
  if(!Entry || !Entry->GetViewModel() || !Entry->GetViewModel()->InstanceId.IsValid())continue;
  TArray<UWidget*> Widgets;Entry->WidgetTree->GetAllWidgets(Widgets);
  TestFalse(TEXT("Inventory cards contain no inline text"),Widgets.ContainsByPredicate([](UWidget* Widget){return Widget->IsA<UTextBlock>();}));
  auto* Button=Cast<UButton>(Entry->GetWidgetFromName(TEXT("SelectButton")));
  if(!TestNotNull(TEXT("Image selection button"),Button))continue;
  Button->OnClicked.Broadcast();++Clicked;
  auto* Details=Cast<UTextBlock>(Menu->GetWidgetFromName(TEXT("Detail_NameText")));
  auto* Effects=Cast<UTextBlock>(Menu->GetWidgetFromName(TEXT("Detail_EffectsText")));
  auto* Icon=Cast<UImage>(Menu->GetWidgetFromName(TEXT("Detail_Icon")));
  const auto& Presentation=Entry->GetViewModel()->Presentation;
  const FGuid ClickedId=Entry->GetViewModel()->InstanceId;
  if(bPreview && Samples.ContainsByPredicate([ClickedId](const auto& Item){return Item.InstanceId==ClickedId;}))
   TestTrue(TEXT("Stat identifiers are shown as readable Korean effects"),Presentation.Effects.ToString().Contains(TEXT("최대 체력")));
  TestTrue(TEXT("Click updates lower name"),Details && Details->GetText().EqualTo(Presentation.Name));
  TestTrue(TEXT("Click updates lower rolled effects"),Effects && Effects->GetText().EqualTo(Presentation.Effects));
  TestTrue(TEXT("Click updates lower artwork"),Icon && Icon->GetBrush().GetResourceObject()==Presentation.Icon);
 }
 TestTrue(TEXT("At least one actual inventory image was clicked"),Clicked>0);
 // Inspect shared inventory-tab loadout without enabling equipment mutations.
 auto* LoadoutClass=LoadClass<UASModuleLoadoutWidget>(nullptr,TEXT("/Game/ApocalypseSurvival/Modules/UI/WBP_ModuleLoadout.WBP_ModuleLoadout_C"));
 auto* Loadout=CreateWidget<UASModuleLoadoutWidget>(Player,LoadoutClass);
 Loadout->ShowLobbyLoadout({Samples[0]});Loadout->SetSlotSelectionEnabled(false);Loadout->AddToViewport();
 auto* Slots=Cast<UPanelWidget>(Loadout->GetWidgetFromName(TEXT("SlotsPanel")));
 auto* Slot=Slots && Slots->GetChildrenCount()?Cast<UASModuleEntryWidget>(Slots->GetChildAt(0)):nullptr;
 if(TestNotNull(TEXT("Equipped image slot"),Slot))
 {
  TestTrue(TEXT("Read-only equipped module can still be inspected"),Slot->GetViewModel()->Presentation.bCanSelect);
  TArray<UWidget*> Widgets;Slot->WidgetTree->GetAllWidgets(Widgets);
  TestFalse(TEXT("Equipped slots contain no inline text"),Widgets.ContainsByPredicate([](UWidget* Widget){return Widget->IsA<UTextBlock>();}));
  if(auto* Button=Cast<UButton>(Slot->GetWidgetFromName(TEXT("SelectButton"))))Button->OnClicked.Broadcast();
  auto* Name=Cast<UTextBlock>(Loadout->GetWidgetFromName(TEXT("Inspect_NameText")));
  TestTrue(TEXT("Inventory-tab click updates its lower explanation"),Name && Name->GetText().EqualTo(Slot->GetViewModel()->Presentation.Name));
 }
 Loadout->RemoveFromParent();
 if(bPreview)
 {
  TArray<FASModuleInstanceData> Preview;
  for(const FName Id:{FName(TEXT("OutputAmplifier")),FName(TEXT("BioArmor")),FName(TEXT("AetherCapacitor"))})
   if(const auto* Sample=Samples.FindByPredicate([Id](const auto& Item){return Item.ModuleId==Id;}))Preview.Add(*Sample);
  Menu->GetLoadoutWidget()->ShowLobbyLoadout(Preview);
  ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
  FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([]()
  {
   FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/ModuleArtwork.png"),true,false);return true;
  }));
  ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
 }
 return true;
}
#endif
