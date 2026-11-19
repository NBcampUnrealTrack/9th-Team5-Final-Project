#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ViewModels/ASLobbyViewModel.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASLobbyViewModelTest,
	"ApocalypseSurvival.UI.LobbyViewModel.StateAndNotifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASLobbyViewModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASLobbyGameState* State = World->SpawnActor<AASLobbyGameState>();
	UASLobbyViewModel* Model = NewObject<UASLobbyViewModel>();
	auto* Local = World->SpawnActor<APlayerState>(); Local->SetPlayerId(0);
	Model->Refresh(nullptr, Local, false, true);
	TestFalse(TEXT("Without state, ready is disabled"), Model->IsReadyEnabled());
	TestFalse(TEXT("Without state, start is disabled"), Model->IsStartEnabled());
	int32 Changes = 0;
	const FDelegateHandle Handle = Model->AddFieldValueChangedDelegate(
		UASLobbyViewModel::FFieldNotificationClassDescriptor::PlayerListText,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&Changes](UObject*, UE::FieldNotification::FFieldId) { ++Changes; }));
	FASLobbyPlayerInfo Host;
	Host.PlayerId = 0;
	Host.PlayerName = TEXT("Host");
	Host.bIsHost = true;
	FASLobbyPlayerInfo Guest;
	Guest.PlayerId = 1;
	Guest.PlayerName = TEXT("Guest");
	Guest.bIsReady = true;
	State->UpdateLobby({Host, Guest}, false, false);
	Model->Refresh(State, Local, true, true);
	TestEqual(TEXT("Player names, host marker and readiness are projected"), Model->GetPlayerListText().ToString(),
		FString(TEXT("Host (방장) : 준비 중\nGuest : 준비 완료\n")));
	TestEqual(TEXT("Changed player list notifies once"), Changes, 1);
	Model->Refresh(State, Local, true, true);
	TestEqual(TEXT("Unchanged state does not notify again"), Changes, 1);
	Host.bIsReady = true;
	State->UpdateLobby({Host, Guest}, true, false);
	Model->Refresh(State, Local, true, true);
	TestTrue(TEXT("Ready host can start"), Model->IsStartEnabled());
	TestEqual(TEXT("Host start button is visible"), Model->GetStartVisibility(), ESlateVisibility::Visible);
	Local->SetPlayerId(1);
	Model->Refresh(State, Local, true, true);
	TestFalse(TEXT("Guest cannot start"), Model->IsStartEnabled());
	TestEqual(TEXT("Guest start button is collapsed"), Model->GetStartVisibility(), ESlateVisibility::Collapsed);
	TestFalse(TEXT("Guest presentation hides host-only controls"), Model->IsHost());
	State->UpdateLobby({Guest}, false, true);
	Model->Refresh(State, Local, true, true);
	TestFalse(TEXT("Travelling disables readiness"), Model->IsReadyEnabled());
	TestFalse(TEXT("Departure removes the host from the list"), Model->GetPlayerListText().ToString().Contains(TEXT("Host")));
	TestEqual(TEXT("Travelling status is projected"), Model->GetLobbyStatusText().ToString(), FString(TEXT("출격을 준비하고 있습니다.")));
	Model->RemoveFieldValueChangedDelegate(UASLobbyViewModel::FFieldNotificationClassDescriptor::PlayerListText, Handle);
	World->DestroyWorld(false);
	return true;
}

#endif
