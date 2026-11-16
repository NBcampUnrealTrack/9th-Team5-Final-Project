#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Interaction/ASLobbyServiceNpc.h"
#include "Interaction/UI/ASNpcNameplateComponent.h"
#include "Interaction/UI/ASNpcNameplateWidget.h"
#include "Quests/Dialogue/ASQuestNpc.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "Tests/AutomationCommon.h"
#include "Core/Framework/ASPlayerController.h"
#include "Core/UI/ASUIManagerSubsystem.h"
#include "Items/Interaction/ASItemInteractionComponent.h"
#include "Quests/Dialogue/ASQuestDialogueComponent.h"
#include "Quests/Dialogue/ASQuestDialogueWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "Widgets/SWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNpcNameplateTest, "ApocalypseSurvival.Lobby.NpcNameplates",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASNpcNameplateTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.World() && Context.WorldType == EWorldType::Game
			&& AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())) { World = Context.World(); break; }
	if (!TestNotNull(TEXT("Private lobby is running"), World)) return false;
	const auto Verify = [this](UASNpcNameplateComponent* Component, UStaticMeshComponent* Mesh, const FText& Name, const FText& Role)
	{
		if (!TestNotNull(TEXT("NPC has a nameplate component"), Component)) return;
		TestTrue(TEXT("Nameplate faces the camera in screen space"), Component->GetWidgetSpace() == EWidgetSpace::Screen);
		TestTrue(TEXT("Nameplate does not block world clicks"), Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		TestTrue(TEXT("Nameplate is above the scaled NPC mesh"), Component->GetComponentLocation().Z > Mesh->Bounds.GetBox().Max.Z);
		auto* Widget = Cast<UASNpcNameplateWidget>(Component->GetUserWidgetObject());
		if (!TestNotNull(TEXT("Nameplate uses authored widget"), Widget)) return;
		TestTrue(TEXT("Nameplate accepts interaction clicks"), Widget->GetVisibility() == ESlateVisibility::Visible);
		auto* NameBlock = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("NameText")));
		auto* RoleBlock = Cast<UTextBlock>(Widget->GetWidgetFromName(TEXT("RoleText")));
		TestTrue(TEXT("NPC name is readable before interaction"), NameBlock && NameBlock->GetText().EqualTo(Name.IsEmpty() ? Role : Name));
		TestTrue(TEXT("NPC role is supplied before interaction"), RoleBlock && RoleBlock->GetText().EqualTo(Role));
	};
	TSet<EASLobbyService> Services;
	for (TActorIterator<AASLobbyServiceNpc> It(World); It; ++It)
	{
		Services.Add(It->Service);
		Verify(It->Nameplate, It->Mesh, It->DisplayName, It->GetServiceLabel());
		const FText Original = It->DisplayName;
		It->DisplayName = NSLOCTEXT("NpcNameplateTest", "CustomName", "정비사");
		It->RefreshNameplate();
		Verify(It->Nameplate, It->Mesh, It->DisplayName, It->GetServiceLabel());
		It->DisplayName = Original; It->RefreshNameplate();
	}
	TestEqual(TEXT("All three lobby services have labels"), Services.Num(), 3);
	int32 QuestCount = 0;
	for (TActorIterator<AASQuestNpc> It(World); It; ++It)
	{
		++QuestCount;
		Verify(It->Nameplate, It->Mesh, It->GetDisplayName(), It->NameplateRole);
	}
	TestTrue(TEXT("Quest NPC has a label too"), QuestCount > 0);
	if (FParse::Param(FCommandLine::Get(), TEXT("CaptureNpcNameplates")))
	{
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([]()
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/LobbyNpcNameplates.png"), true, false);
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASNpcNameplateInteractionTest, "ApocalypseSurvival.Lobby.NpcNameplateInteraction",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FASNpcNameplateInteractionTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.World() && Context.WorldType == EWorldType::Game
			&& AASPrivateLobbyGameMode::IsPrivateLobby(Context.World())) { World = Context.World(); break; }
	if (!TestNotNull(TEXT("Private lobby is running"), World)) return false;
	auto* Player = Cast<AASPlayerController>(World->GetFirstPlayerController());
	if (!Player || !Player->GetPawn() || !Player->GetLocalPlayer()) return false;
	APawn* Pawn = Player->GetPawn();
	const FTransform OriginalTransform = Pawn->GetActorTransform();
	auto* UI = Player->GetLocalPlayer()->GetSubsystem<UASUIManagerSubsystem>();
	auto* Interaction = Player->GetItemInteractionComponent();
	const auto Click = [this](UASNpcNameplateComponent* Component, FKey Key)
	{
		auto* Widget = Cast<UASNpcNameplateWidget>(Component->GetUserWidgetObject());
		if (!TestNotNull(TEXT("Clickable NPC label exists"), Widget)) return;
		const FPointerEvent Event(0, FVector2D::ZeroVector, FVector2D::ZeroVector, TSet<FKey>{Key}, Key, 0, FModifierKeysState());
		TestTrue(TEXT("Label consumes click before gameplay input"), Widget->TakeWidget()->OnMouseButtonDown(FGeometry(), Event).IsEventHandled());
	};
	AASLobbyServiceNpc* MatchmakingNpc = nullptr;
	for (TActorIterator<AASLobbyServiceNpc> It(World); It; ++It)
	{
		const FName Screen = It->Service == EASLobbyService::Modules ? TEXT("ModuleMenu") :
			It->Service == EASLobbyService::Characters ? TEXT("PrivateCharacterSelection") : TEXT("Matchmaking");
		if (It->Service == EASLobbyService::Matchmaking) MatchmakingNpc = *It;
		for (const FKey Key : {EKeys::LeftMouseButton, EKeys::RightMouseButton})
		{
			Pawn->SetActorLocation(It->GetActorLocation() + FVector(120, 0, 20));
			Click(It->Nameplate, Key);
			TestNotNull(TEXT("Clicking service label opens its own window"), UI->GetScreen(Screen));
			TestFalse(TEXT("Labels cannot interact through an open modal"), Player->RequestNpcInteraction(*It));
			UI->CloseAllScreens();
		}
	}
	for (TActorIterator<AASQuestNpc> It(World); It; ++It)
	{
		for (const FKey Key : {EKeys::LeftMouseButton, EKeys::RightMouseButton})
		{
			Pawn->SetActorLocation(It->GetActorLocation() + FVector(120, 0, 20));
			Click(It->Nameplate, Key);
			TArray<UUserWidget*> Dialogues;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Dialogues, UASQuestDialogueWidget::StaticClass(), true);
			TestTrue(TEXT("Clicking quest label opens dialogue"), Dialogues.ContainsByPredicate([](const UUserWidget* Widget) { return Widget->IsInViewport(); }));
			if (auto* Dialogue = Player->PlayerState->FindComponentByClass<UASQuestDialogueComponent>()) Dialogue->ServerCloseDialogue();
		}
	}
	if (TestNotNull(TEXT("Matching NPC exists for approach test"), MatchmakingNpc))
	{
		const FVector Start = MatchmakingNpc->GetActorLocation() + FVector(0, 600, 20);
		Pawn->SetActorLocation(Start);
		Click(MatchmakingNpc->Nameplate, EKeys::LeftMouseButton);
		TestTrue(TEXT("Distant nameplate queues approach"), Interaction->HasPendingInteraction());
		TestNull(TEXT("Distant click does not bypass interaction range"), UI->GetScreen(TEXT("Matchmaking")));
		for (int32 Frame = 0; Frame < 240; ++Frame) { ++GFrameCounter; World->Tick(LEVELTICK_All, 1.f / 60); }
		TestTrue(TEXT("Nameplate click moves pawn toward NPC"), FVector::Dist2D(Start, Pawn->GetActorLocation()) > 200.f);
		TestNotNull(TEXT("Reaching NPC opens matching window automatically"), UI->GetScreen(TEXT("Matchmaking")));
	}
	UI->CloseAllScreens();
	Interaction->CancelPendingInteraction();
	Player->StopMovement();
	Pawn->SetActorTransform(OriginalTransform);
	return true;
}
#endif
