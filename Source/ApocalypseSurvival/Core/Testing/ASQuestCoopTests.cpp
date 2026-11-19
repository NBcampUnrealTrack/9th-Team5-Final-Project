#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Characters/Enemy/ASMonsterCharacter.h"
#include "Core/Framework/ASGameState.h"
#include "Items/ASItemInstance.h"
#include "Items/Data/ASItemDefinition.h"
#include "Items/Inventory/ASInventoryComponent.h"
#include "Items/Loot/ASLootChest.h"
#include "Items/UI/ViewModels/ASInventoryViewModel.h"
#include "Quests/ASQuestComponent.h"
#include "Quests/ASQuestEventLibrary.h"
#include "Quests/Data/ASQuestDefinition.h"
#include "Quests/Data/ASQuestTags.h"
#include "Quests/World/ASQuestMonsterSpawner.h"
#include "Quests/World/ASQuestArea.h"
#include "Quests/World/ASQuestTargetRegistry.h"
#include "TimerManager.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "Quests/UI/ASQuestInventoryWidget.h"
#include "Quests/UI/ViewModels/ASQuestInventoryViewModel.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Interaction/UI/ASNpcNameplateWidget.h"

namespace
{
struct FQuestWorld
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	UWorld* World;
	FQuestWorld()
	{
		Instance->InitializeStandalone(FName(TEXT("QuestCoopTest")));
		World = Instance->GetWorld();
		World->InitializeActorsForPlay(FURL());
	}
	~FQuestWorld()
	{
		Instance->Shutdown();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	}
	UASQuestComponent* MakePlayer(APlayerController*& Controller)
	{
		Controller = World->SpawnActor<APlayerController>();
		Controller->PlayerState = World->SpawnActor<APlayerState>();
		auto* Quests = NewObject<UASQuestComponent>(Controller->PlayerState);
		Controller->PlayerState->AddInstanceComponent(Quests);
		Quests->RegisterComponent();
		return Quests;
	}
};

FASQuestSaveData ChapterSave(int32 Chapter, int32 FirstCount = 0, int32 SecondCount = 0)
{
	FASQuestSaveData Data;
	FASQuestSaveRecord Record;
	Record.QuestId = FName(*FString::Printf(TEXT("Main.Chapter%02d"), Chapter));
	if (Chapter == 1)
	{
		FASQuestObjectiveProgress Goal; Goal.ObjectiveId = TEXT("ReadDiary"); Goal.CurrentCount = FirstCount;
		Record.Objectives.Add(Goal);
	}
	else if (Chapter == 2)
	{
		FASQuestObjectiveProgress Goal; Goal.ObjectiveId = TEXT("EnterLab"); Goal.CurrentCount = FirstCount;
		Record.Objectives.Add(Goal);
		Goal.ObjectiveId = TEXT("CollectRecord"); Goal.CurrentCount = SecondCount;
		Record.Objectives.Add(Goal);
	}
	Data.Quests.Add(Record);
	return Data;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestHostSpawnerTest,
	"ApocalypseSurvival.Quests.HostControlsMonsterSpawnsOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASQuestHostSpawnerTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController* HostController;
	UASQuestComponent* Host = Fixture.MakePlayer(HostController);
	// Manually spawned controllers have no ULocalPlayer; mirror the listen host explicitly.
	HostController->Player = NewObject<ULocalPlayer>(GEngine);
	TestTrue(TEXT("Host is the server's local controller"), HostController->IsLocalController());
	FString Error;
	if (!TestTrue(TEXT("Restore host chapter"), Host->RestoreSaveData(ChapterSave(2), Error))) return false;
	auto* Spawner = Fixture.World->SpawnActor<AASQuestMonsterSpawner>(FVector(3000, 0, 150), FRotator::ZeroRotator);
	Spawner->QuestDefinition = LoadObject<UASQuestDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Quests/DA_MainQuest_Chapter02.DA_MainQuest_Chapter02"));
	Spawner->ObjectiveId = TEXT("CollectRecord");
	Spawner->MonsterClass = FSoftClassPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/BP_ArmoredSpider.BP_ArmoredSpider_C"));
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("No monster before laboratory objective"), Spawner->GetAliveMonsterCount(), 0);
	TestTrue(TEXT("Restore host laboratory completion"), Host->RestoreSaveData(ChapterSave(2, 1), Error));
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("Host's active kill objective spawns one monster"), Spawner->GetAliveMonsterCount(), 1);
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("Repeated refresh does not duplicate monsters"), Spawner->GetAliveMonsterCount(), 1);
	APlayerController *AlignedController, *BehindController;
	UASQuestComponent* Aligned = Fixture.MakePlayer(AlignedController);
	UASQuestComponent* Behind = Fixture.MakePlayer(BehindController);
	TestTrue(TEXT("Restore aligned player"), Aligned->RestoreSaveData(ChapterSave(2, 1), Error));
	TestTrue(TEXT("Restore player with an earlier objective"), Behind->RestoreSaveData(ChapterSave(2), Error));
	FASQuestProgress Progress;
	Host->GetQuestProgress(TEXT("Main.Chapter02"), Progress);
	FASQuestEventLibrary::ReportMonsterDefeated(Fixture.World,
		Progress.Definition->Objectives[1].GetTargetMonsterDefinition(), AlignedController);
	Host->GetQuestProgress(TEXT("Main.Chapter02"), Progress);
	TestEqual(TEXT("Teammate kill advances host"), Progress.Objectives[1].CurrentCount, 1);
	Aligned->GetQuestProgress(TEXT("Main.Chapter02"), Progress);
	TestEqual(TEXT("Aligned teammate also advances"), Progress.Objectives[1].CurrentCount, 1);
	Behind->GetQuestProgress(TEXT("Main.Chapter02"), Progress);
	TestEqual(TEXT("Earlier personal objective does not receive kill credit"), Progress.Objectives[1].CurrentCount, 0);
	TestTrue(TEXT("Complete host objective"), Host->RestoreSaveData(ChapterSave(2, 1, 1), Error));
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("Completed host objective removes remaining live monsters"), Spawner->GetAliveMonsterCount(), 0);
	TestTrue(TEXT("Restore different host chapter"), Host->RestoreSaveData(ChapterSave(1), Error));
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("Other host chapter does not spawn chapter two monsters"), Spawner->GetAliveMonsterCount(), 0);
	TestTrue(TEXT("Host can activate a new encounter"), Host->RestoreSaveData(ChapterSave(2, 1), Error));
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("New host objective creates an encounter again"), Spawner->GetAliveMonsterCount(), 1);
	AASGameState* GameState = Fixture.World->SpawnActor<AASGameState>();
	Fixture.World->SetGameState(GameState);
	GameState->SetPhase(EGamePhase::Victory, 0.0f);
	Spawner->RefreshSpawnState();
	TestEqual(TEXT("Run end removes encounter and prevents spawning"), Spawner->GetAliveMonsterCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestPersonalChestTest,
	"ApocalypseSurvival.Quests.PersonalChestIgnoresHostChapter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASQuestPersonalChestTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController *HostController, *GuestController, *OtherController;
	UASQuestComponent* Host = Fixture.MakePlayer(HostController);
	UASQuestComponent* Guest = Fixture.MakePlayer(GuestController);
	UASQuestComponent* Other = Fixture.MakePlayer(OtherController);
	FString Error;
	if (!TestTrue(TEXT("Host is on chapter two"), Host->RestoreSaveData(ChapterSave(2), Error))
		|| !TestTrue(TEXT("Guest is on chapter one"), Guest->RestoreSaveData(ChapterSave(1), Error))
		|| !TestTrue(TEXT("Other guest is on chapter one"), Other->RestoreSaveData(ChapterSave(1), Error))) return false;
	auto* Diary = LoadObject<UASItemDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Quests/Items/DA_Quest_ExpeditionDiary.DA_Quest_ExpeditionDiary"));
	if (!TestNotNull(TEXT("Diary asset"), Diary)) return false;
	auto* Chest = Fixture.World->SpawnActor<AASLootChest>();
	FASItemGrant Grant; Grant.ItemDefinition = Diary; Grant.Quantity = 1;
	if (!TestTrue(TEXT("Configure chest"), Chest->SetInitialLoot({Grant}))
		|| !TestTrue(TEXT("Initialize chest"), Chest->InitializeInitialLoot(Error))) return false;
	UASItemInstance* Template = Chest->GetLootInventory()->FindFirstItem(Diary);
	if (!TestNotNull(TEXT("Personal quest loot template"), Template)) return false;
	auto* GuestView = NewObject<UASInventoryViewModel>();
	auto* OtherView = NewObject<UASInventoryViewModel>();
	auto* HostView = NewObject<UASInventoryViewModel>();
	GuestView->Initialize(Chest->GetLootInventory(), GuestController);
	OtherView->Initialize(Chest->GetLootInventory(), OtherController);
	HostView->Initialize(Chest->GetLootInventory(), HostController);
	TestFalse(TEXT("Host has no diary objective, so does not see diary"), HostView->IsLootItemVisible(Template));
	TestTrue(TEXT("Guest sees their own diary"), GuestView->IsLootItemVisible(Template));
	TestTrue(TEXT("Other guest independently sees diary"), OtherView->IsLootItemVisible(Template));
	auto Take = [&](APlayerController* Controller)
	{
		APawn* Pawn = Fixture.World->SpawnActor<APawn>();
		Controller->Possess(Pawn);
		auto* Inventory = NewObject<UASInventoryComponent>(Controller->PlayerState);
		Inventory->RegisterComponent();
		return Chest->TakeLoot(Pawn, Inventory, Template->GetInstanceId(), 1);
	};
	TestEqual(TEXT("Guest can collect despite different host chapter"), Take(GuestController), 1);
	TestFalse(TEXT("Collected diary disappears for guest"), GuestView->IsLootItemVisible(Template));
	TestTrue(TEXT("Other guest still sees diary"), OtherView->IsLootItemVisible(Template));
	TestEqual(TEXT("Other guest can also collect"), Take(OtherController), 1);
	TestEqual(TEXT("Shared template remains available"), Template->GetQuantity(), 1);
	TestEqual(TEXT("Duplicate collection rejected"), Guest->CollectQuestItem(Diary, 1), 0);
	GuestView->Shutdown(); OtherView->Shutdown(); HostView->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestMapMarkersTest,
	"ApocalypseSurvival.Quests.MapMarkersFollowPersonalObjectives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASQuestMapMarkersTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController *HostController, *GuestController;
	UASQuestComponent* Host = Fixture.MakePlayer(HostController);
	HostController->Player = NewObject<ULocalPlayer>(GEngine);
	UASQuestComponent* Guest = Fixture.MakePlayer(GuestController);
	FString Error;
	if (!TestTrue(TEXT("Host chapter two restored"), Host->RestoreSaveData(ChapterSave(2), Error))
		|| !TestTrue(TEXT("Guest chapter one restored"), Guest->RestoreSaveData(ChapterSave(1), Error))) return false;
	FASQuestProgress Progress;
	Host->GetQuestProgress(TEXT("Main.Chapter02"), Progress);
	const FVector AreaLocation(1000, 5000, 0), ChestLocation(2000, 5000, 0), SpawnLocation(3000, 5000, 150), NpcLocation(4000, 5000, 0);
	auto* Area = Fixture.World->SpawnActor<AASQuestArea>(AreaLocation, FRotator::ZeroRotator);
	Area->TargetTag = Progress.Definition->Objectives[0].GetTargetTag();
	auto* Chest = Fixture.World->SpawnActor<AASLootChest>(ChestLocation, FRotator::ZeroRotator);
	auto* Diary = LoadObject<UASItemDefinition>(nullptr, TEXT("/Game/ApocalypseSurvival/Quests/Items/DA_Quest_ExpeditionDiary.DA_Quest_ExpeditionDiary"));
	FASItemGrant Grant; Grant.ItemDefinition = Diary; Grant.Quantity = 1;
	if (!TestTrue(TEXT("Configure marker chest"), Chest->SetInitialLoot({Grant}))
		|| !TestTrue(TEXT("Initialize marker chest"), Chest->InitializeInitialLoot(Error))) return false;
	Host->RefreshQuestMapMarkers(); Guest->RefreshQuestMapMarkers();
	TestTrue(TEXT("Unvisited laboratory is marked without vision or discovery"), Host->GetQuestMapMarkerLocations().Contains(AreaLocation));
	TestFalse(TEXT("Host does not see guest's diary target"), Host->GetQuestMapMarkerLocations().Contains(ChestLocation));
	TestTrue(TEXT("Guest sees personal diary target despite different host chapter"), Guest->GetQuestMapMarkerLocations().Contains(ChestLocation));
	TestFalse(TEXT("Guest does not see host's laboratory target"), Guest->GetQuestMapMarkerLocations().Contains(AreaLocation));
	auto* Spawner = Fixture.World->SpawnActor<AASQuestMonsterSpawner>(SpawnLocation, FRotator::ZeroRotator);
	Spawner->QuestDefinition = Progress.Definition;
	Spawner->ObjectiveId = TEXT("CollectRecord");
	Spawner->MonsterClass = FSoftClassPath(TEXT("/Game/ApocalypseSurvival/Characters/Enemy/Spider/BP_ArmoredSpider.BP_ArmoredSpider_C"));
	Host->RestoreSaveData(ChapterSave(2, 1), Error);
	Host->RefreshQuestMapMarkers();
	TestFalse(TEXT("Completed region marker disappears"), Host->GetQuestMapMarkerLocations().Contains(AreaLocation));
	TestFalse(TEXT("Inactive spawner is not a quest destination"), Host->GetQuestMapMarkerLocations().Contains(SpawnLocation));
	Spawner->RefreshSpawnState(); Host->RefreshQuestMapMarkers();
	TestTrue(TEXT("Active host encounter marks its region"), Host->GetQuestMapMarkerLocations().Contains(SpawnLocation));
	TestEqual(TEXT("Guest can independently collect the diary"), Guest->CollectQuestItem(Diary, 1), 1);
	TestFalse(TEXT("Personal collection removes the chest marker"), Guest->GetQuestMapMarkerLocations().Contains(ChestLocation));
	Host->RestoreSaveData(ChapterSave(2, 1, 1), Error);
	TestEqual(TEXT("Boss waiting has no stale region or premature turn-in marker"), Host->GetQuestMapMarkerLocations().Num(), 0);
	auto* Npc = Fixture.World->SpawnActor<AASQuestNpc>(NpcLocation, FRotator::ZeroRotator);
	Npc->NpcId = TEXT("Researcher");
	FASQuestSaveData Ready = ChapterSave(2, 1, 1);
	Ready.Quests[0].Status = EASQuestStatus::ReadyToTurnIn;
	Host->RestoreSaveData(Ready, Error);
	TestFalse(TEXT("Ready-to-turn-in does not add an NPC map marker"), Host->GetQuestMapMarkerLocations().Contains(NpcLocation));
	Ready.Quests[0].Status = EASQuestStatus::RewardClaimed;
	Host->RestoreSaveData(Ready, Error);
	TestEqual(TEXT("Claimed quest removes all markers"), Host->GetQuestMapMarkerLocations().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestJournalTabsTest,
	"ApocalypseSurvival.Quests.JournalSeparatesOngoingAndCompleted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASQuestJournalTabsTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController* Controller;
	UASQuestComponent* Quests = Fixture.MakePlayer(Controller);
	Controller->Player = NewObject<ULocalPlayer>(GEngine);
	FASQuestSaveData Save = ChapterSave(1, 1);
	Save.Quests[0].Status = EASQuestStatus::RewardClaimed;
	Save.Quests.Append(ChapterSave(2, 1, 1).Quests);
	Save.Quests[1].Status = EASQuestStatus::ReadyToTurnIn;
	FString Error;
	if (!TestTrue(TEXT("Restore mixed quest history"), Quests->RestoreSaveData(Save, Error))) return false;
	auto* Model = NewObject<UASQuestInventoryViewModel>();
	Model->Initialize(Controller);
	TestEqual(TEXT("Default tab is ongoing"), Model->Presentation.SelectedTab, EASQuestJournalTab::InProgress);
	TestEqual(TEXT("Ongoing count includes ready-to-report quest"), Model->Presentation.InProgressCount, 1);
	TestEqual(TEXT("Completed count includes only reported quest"), Model->Presentation.CompletedCount, 1);
	if (TestEqual(TEXT("Only one ongoing entry"), Model->Presentation.Entries.Num(), 1))
	{
		TestEqual(TEXT("Ready quest stays in ongoing tab"), Model->Presentation.Entries[0].QuestId, FName(TEXT("Main.Chapter02")));
		TestTrue(TEXT("Ready quest retains report prompt"), Model->Presentation.Entries[0].bReadyToReport);
	}
	Model->SelectTab(EASQuestJournalTab::Completed);
	if (TestEqual(TEXT("Only one completed entry"), Model->Presentation.Entries.Num(), 1))
		TestEqual(TEXT("Completed tab shows reported chapter"), Model->Presentation.Entries[0].QuestId, FName(TEXT("Main.Chapter01")));
	Save.Quests[1].Status = EASQuestStatus::RewardClaimed;
	TestTrue(TEXT("Report another quest while journal is open"), Quests->RestoreSaveData(Save, Error));
	TestEqual(TEXT("Completed list updates without reopening"), Model->Presentation.Entries.Num(), 2);
	TestEqual(TEXT("Completed count updates"), Model->Presentation.CompletedCount, 2);
	Model->SelectTab(EASQuestJournalTab::InProgress);
	TestTrue(TEXT("Ongoing tab is empty after reporting"), Model->Presentation.Entries.IsEmpty());
	TestFalse(TEXT("Empty ongoing tab has explanatory text"), Model->Presentation.EmptyMessage.IsEmpty());
	Model->Shutdown();

	UClass* JournalClass = LoadClass<UASQuestInventoryWidget>(nullptr,
		TEXT("/Game/ApocalypseSurvival/Quests/UI/WBP_QuestInventory.WBP_QuestInventory_C"));
	if (!TestNotNull(TEXT("Authored journal widget"), JournalClass)) return false;
	UASQuestInventoryWidget* Journal = CreateWidget<UASQuestInventoryWidget>(Controller, JournalClass);
	if (!TestNotNull(TEXT("Journal widget can be constructed"), Journal)) return false;
	TSharedRef<SWidget> Slate = Journal->TakeWidget();
	auto* CompletedButton = Cast<UButton>(Journal->GetWidgetFromName(TEXT("CompletedTabButton")));
	auto* ActiveButton = Cast<UButton>(Journal->GetWidgetFromName(TEXT("InProgressTabButton")));
	if (TestNotNull(TEXT("Completed tab button exists"), CompletedButton) && TestNotNull(TEXT("Ongoing tab button exists"), ActiveButton)
		&& TestNotNull(TEXT("Widget viewmodel exists"), Journal->GetViewModel()))
	{
		CompletedButton->OnClicked.Broadcast();
		TestEqual(TEXT("Clicking completed selects completed tab"), Journal->GetViewModel()->Presentation.SelectedTab, EASQuestJournalTab::Completed);
		TestEqual(TEXT("Widget lists completed quests"), Journal->GetViewModel()->Presentation.Entries.Num(), 2);
		ActiveButton->OnClicked.Broadcast();
		TestEqual(TEXT("Clicking ongoing selects ongoing tab"), Journal->GetViewModel()->Presentation.SelectedTab, EASQuestJournalTab::InProgress);
		Journal->GetViewModel()->Shutdown();
	}
	Journal->ReleaseSlateResources(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestTargetRegistryTest,
	"ApocalypseSurvival.Quests.TargetRegistryUpdatesPersonalMarkers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASQuestTargetRegistryTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController* Controller;
	auto* Quests = Fixture.MakePlayer(Controller);
	FString Error;
	if (!TestTrue(TEXT("Restore personal chapter"),Quests->RestoreSaveData(ChapterSave(2),Error))) return false;
	auto* Targets = Fixture.World->GetSubsystem<UASQuestTargetRegistry>();
	if (!TestNotNull(TEXT("One target registry per world"),Targets)) return false;
	int32 Changes = 0;
	const auto Handle = Targets->OnTargetsChanged.AddLambda([&Changes]() { ++Changes; });
	const FVector Position(1200,3100,0);
	auto* Area = Fixture.World->SpawnActor<AASQuestArea>(Position,FRotator::ZeroRotator);
	Area->TargetTag = ASGameplayTags::Quest_Target_Laboratory;
	auto* Chest = Fixture.World->SpawnActor<AASLootChest>();
	TestTrue(TEXT("Spawned region is indexed without another world search"),Targets->GetAreas().Contains(Area));
	TestTrue(TEXT("Spawned chest is indexed"),Targets->GetChests().Contains(Chest));
	TestFalse(TEXT("Construction changes wait until next tick"),Quests->GetQuestMapMarkerLocations().Contains(Position));
	Fixture.World->GetTimerManager().Tick(.01f);
	TestEqual(TEXT("Changes in one frame are coalesced"),Changes,1);
	TestTrue(TEXT("Target registration automatically refreshes personal markers"),Quests->GetQuestMapMarkerLocations().Contains(Position));
	Area->Destroy(); Chest->Destroy();
	TestFalse(TEXT("Destroyed region is removed from the index"),Targets->GetAreas().Contains(Area));
	TestFalse(TEXT("Destroyed chest is removed from the index"),Targets->GetChests().Contains(Chest));
	Quests->RefreshQuestMapMarkers();
	TestFalse(TEXT("Removed target cannot leave a stale marker"),Quests->GetQuestMapMarkerLocations().Contains(Position));
	Targets->OnTargetsChanged.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASQuestNpcIndicatorTest,
	"ApocalypseSurvival.Quests.NpcIndicatorsFollowLocalQuestProgress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FASQuestNpcIndicatorTest::RunTest(const FString& Parameters)
{
	FQuestWorld Fixture;
	APlayerController *HostController, *GuestController;
	auto* Host = Fixture.MakePlayer(HostController);
	auto* Guest = Fixture.MakePlayer(GuestController);
	HostController->SetPlayer(NewObject<ULocalPlayer>(GEngine));
	GuestController->SetPlayer(NewObject<ULocalPlayer>(GEngine));
	auto* Npc = Fixture.World->SpawnActor<AASQuestNpc>();
	Npc->NpcId = TEXT("Researcher");
	TestEqual(TEXT("An unrestored profile has no icon"),Host->GetNpcQuestIndicator(Npc->GetNpcId()),EASQuestNpcIndicator::None);
	FString Error;
	auto GuestSave = ChapterSave(1,1);
	GuestSave.Quests[0].Status = EASQuestStatus::RewardClaimed;
	GuestSave.Quests.Append(ChapterSave(2).Quests);
	if (!TestTrue(TEXT("Host starts with available offers"),Host->RestoreSaveData(FASQuestSaveData(),Error))
		|| !TestTrue(TEXT("Guest has an ongoing quest"),Guest->RestoreSaveData(GuestSave,Error))) return false;
	TestEqual(TEXT("New available offer uses exclamation"),Host->GetNpcQuestIndicator(Npc->GetNpcId()),EASQuestNpcIndicator::Available);
	TestEqual(TEXT("An ongoing reminder is not a new offer"),Guest->GetNpcQuestIndicator(Npc->GetNpcId()),EASQuestNpcIndicator::None);
	TestEqual(TEXT("Unrelated NPC has no icon"),Host->GetNpcQuestIndicator(TEXT("OtherNpc")),EASQuestNpcIndicator::None);
	auto* Class = LoadClass<UASNpcNameplateWidget>(nullptr,TEXT("/Game/ApocalypseSurvival/Core/UI/World/WBP_NpcNameplate.WBP_NpcNameplate_C"));
	if (!TestNotNull(TEXT("Authored nameplate"),Class)) return false;
	auto* HostLabel = CreateWidget<UASNpcNameplateWidget>(HostController,Class);
	auto* GuestLabel = CreateWidget<UASNpcNameplateWidget>(GuestController,Class);
	if (!TestNotNull(TEXT("Host nameplate"),HostLabel) || !TestNotNull(TEXT("Guest nameplate"),GuestLabel)) return false;
	HostLabel->SetNpcActor(Npc); GuestLabel->SetNpcActor(Npc);
	const auto HostSlate = HostLabel->TakeWidget();
	const auto GuestSlate = GuestLabel->TakeWidget();
	auto* HostIcon = Cast<UTextBlock>(HostLabel->GetWidgetFromName(TEXT("QuestIndicatorText")));
	auto* GuestIcon = Cast<UTextBlock>(GuestLabel->GetWidgetFromName(TEXT("QuestIndicatorText")));
	if (TestNotNull(TEXT("BP contains indicator text"),HostIcon) && TestNotNull(TEXT("Guest BP contains indicator text"),GuestIcon))
	{
		TestEqual(TEXT("Offer shows ! above the host's NPC"),HostIcon->GetText().ToString(),FString(TEXT("!")));
		TestEqual(TEXT("Same NPC has no symbol for a different quest state"),GuestIcon->GetVisibility(),ESlateVisibility::Collapsed);
		auto Ready = ChapterSave(1,1); Ready.Quests[0].Status = EASQuestStatus::ReadyToTurnIn;
		TestTrue(TEXT("Restore reportable quest"),Host->RestoreSaveData(Ready,Error));
		TestEqual(TEXT("Reportable quest is selected by personal NPC policy"),Host->GetNpcQuestIndicator(Npc->GetNpcId()),EASQuestNpcIndicator::ReadyToTurnIn);
		TestEqual(TEXT("Quest change automatically updates the symbol to ?"),HostIcon->GetText().ToString(),FString(TEXT("?")));
		TestEqual(TEXT("Hand-in takes priority"),HostLabel->GetQuestIndicator(),EASQuestNpcIndicator::ReadyToTurnIn);
		TestEqual(TEXT("Host progress never changes guest symbol"),GuestLabel->GetQuestIndicator(),EASQuestNpcIndicator::None);
		Ready.Quests[0].Status = EASQuestStatus::RewardClaimed;
		TestTrue(TEXT("Restore rewarded quest"),Host->RestoreSaveData(Ready,Error));
		TestEqual(TEXT("Next unlocked offer returns to !"),HostIcon->GetText().ToString(),FString(TEXT("!")));
		HostLabel->SetNpcActor(Fixture.World->SpawnActor<AActor>());
		TestEqual(TEXT("Service or non-quest NPC never shows a quest symbol"),HostIcon->GetVisibility(),ESlateVisibility::Collapsed);
	}
	HostLabel->ReleaseSlateResources(true); GuestLabel->ReleaseSlateResources(true);
	return true;
}

#endif
