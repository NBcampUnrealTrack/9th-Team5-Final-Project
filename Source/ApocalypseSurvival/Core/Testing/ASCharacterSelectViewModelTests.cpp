#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/UI/ViewModels/ASCharacterSelectViewModel.h"
#include "Characters/Player/Data/ASCharacterRoster.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASCharacterSelectViewModelTest,
	"ApocalypseSurvival.UI.CharacterSelectViewModel.StateAndNotifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASCharacterSelectViewModelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASLobbyGameState* State = World->SpawnActor<AASLobbyGameState>();
	if (!TestNotNull(TEXT("Lobby state"), State))
	{
		World->DestroyWorld(false);
		return false;
	}
	UASCharacterSelectViewModel* Model = NewObject<UASCharacterSelectViewModel>();
	UASCharacterDefinition* Definition = NewObject<UASCharacterDefinition>();
	Definition->DisplayName = FText::FromString(TEXT("Test character"));
	UASCharacterRoster* Roster = NewObject<UASCharacterRoster>();
	Roster->Characters.Add(Definition);
	State->CharacterRoster = Roster;
	FASLobbyPlayerInfo Local;
	Local.PlayerId = 7;
	Local.PlayerName = TEXT("Local");
	Local.CharacterIndex = 0;
	FASLobbyPlayerInfo Guest;
	Guest.PlayerId = 8;
	Guest.PlayerName = TEXT("Guest");
	State->UpdateLobby({Local, Guest}, false, false);
	int32 ListChanges = 0;
	const FDelegateHandle Handle = Model->AddFieldValueChangedDelegate(
		UASCharacterSelectViewModel::FFieldNotificationClassDescriptor::PlayerListText,
		INotifyFieldValueChanged::FFieldValueChangedDelegate::CreateLambda(
			[&ListChanges](UObject*, UE::FieldNotification::FFieldId) { ++ListChanges; }));
	Model->RefreshNetwork(State, 7, 29.2f, false);
	TestEqual(TEXT("Countdown rounds up"), Model->GetSelectionTimeText().ToString(), FString(TEXT("30")));
	TestTrue(TEXT("Unconfirmed player can select"), Model->IsSelectionEnabled());
	TestTrue(TEXT("Unconfirmed player can confirm"), Model->IsReadyEnabled());
	TestTrue(TEXT("Roster name and local marker are displayed"),
		Model->GetPlayerListText().ToString().Contains(TEXT("Local (나) : Test character")));
	TestTrue(TEXT("Unknown character uses fallback"), Model->GetPlayerListText().ToString().Contains(TEXT("Guest : 선택 안 함")));
	Model->RefreshNetwork(State, 7, 29.1f, true);
	TestEqual(TEXT("Unchanged list does not notify again"), ListChanges, 1);
	TestFalse(TEXT("Pending request disables confirm"), Model->IsReadyEnabled());
	TestFalse(TEXT("Pending request disables selection"), Model->IsSelectionEnabled());
	TestEqual(TEXT("Pending label"), Model->GetConfirmText().ToString(), FString(TEXT("처리 중...")));
	Local.bCharacterReady = true;
	State->UpdateLobby({Local}, false, false);
	Model->RefreshNetwork(State, 7, 20.0f, false);
	TestTrue(TEXT("Confirmed player can cancel"), Model->IsReadyEnabled());
	TestFalse(TEXT("Confirmed player cannot change character"), Model->IsSelectionEnabled());
	TestEqual(TEXT("Cancel label"), Model->GetConfirmText().ToString(), FString(TEXT("확정 취소")));
	TestFalse(TEXT("Departed player is removed"), Model->GetPlayerListText().ToString().Contains(TEXT("Guest")));
	Model->RefreshNetwork(State, 7, 0.0f, false);
	TestFalse(TEXT("Deadline disables confirmation"), Model->IsReadyEnabled());
	FASCharacterDisplayInfo Info;
	Info.DisplayName = Definition->DisplayName;
	Info.Description = FText::FromString(TEXT("Description"));
	Model->RefreshSelection(0, Info);
	TestTrue(TEXT("Selected details are exposed"), Model->GetSelectedCharacterInfo().Description.EqualTo(Info.Description));
	Model->RemoveFieldValueChangedDelegate(UASCharacterSelectViewModel::FFieldNotificationClassDescriptor::PlayerListText, Handle);
	World->DestroyWorld(false);
	return true;
}

#endif
