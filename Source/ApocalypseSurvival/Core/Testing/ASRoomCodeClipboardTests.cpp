#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Core/Framework/ASLobbyGameState.h"
#include "Core/UI/ViewModels/ASLobbyPartyViewModel.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Engine/World.h"

namespace
{
	struct FScopedClipboardRestore
	{
		FString PreviousContents;

		FScopedClipboardRestore()
		{
			FPlatformApplicationMisc::ClipboardPaste(PreviousContents);
		}

		~FScopedClipboardRestore()
		{
			FPlatformApplicationMisc::ClipboardCopy(*PreviousContents);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FASRoomCodeClipboardTest,
	"ApocalypseSurvival.UI.RoomCodeClipboard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FASRoomCodeClipboardTest::RunTest(const FString& Parameters)
{
	FScopedClipboardRestore ClipboardRestore;
	const FString Sentinel = TEXT("clipboard-preserved");
	FPlatformApplicationMisc::ClipboardCopy(*Sentinel);

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("World"), World)) return false;
	AASLobbyGameState* State = World->SpawnActor<AASLobbyGameState>();
	if (!TestNotNull(TEXT("Lobby state"), State))
	{
		World->DestroyWorld(false);
		return false;
	}
	UASLobbyPartyViewModel* Model = NewObject<UASLobbyPartyViewModel>();

	TestFalse(TEXT("Null state cannot be copied"), Model->CopyRoomCode(nullptr));
	TestEqual(TEXT("Null state leaves clipboard unchanged"), [&Sentinel]()
	{
		FString Contents;
		FPlatformApplicationMisc::ClipboardPaste(Contents);
		return Contents;
	}(), Sentinel);
	TestFalse(TEXT("Empty code cannot be copied"), Model->CopyRoomCode(State));
	State->RoomCode = TEXT("12345");
	TestFalse(TEXT("Short code cannot be copied"), Model->CopyRoomCode(State));
	State->RoomCode = TEXT("1234567");
	TestFalse(TEXT("Long code cannot be copied"), Model->CopyRoomCode(State));
	State->RoomCode = TEXT("12A456");
	TestFalse(TEXT("Non-numeric code cannot be copied"), Model->CopyRoomCode(State));
	TestEqual(TEXT("Invalid code leaves clipboard unchanged"), [&Sentinel]()
	{
		FString Contents;
		FPlatformApplicationMisc::ClipboardPaste(Contents);
		return Contents;
	}(), Sentinel);
	Model->Refresh(State, nullptr, true, true);
	TestFalse(TEXT("Invalid code disables copy"), Model->Presentation.bCanCopyRoomCode);

	State->RoomCode = TEXT("123456");
	Model->Refresh(State, nullptr, true, true);
	TestTrue(TEXT("Valid code enables copy"), Model->Presentation.bCanCopyRoomCode);
	TestTrue(TEXT("Valid code copies successfully"), Model->CopyRoomCode(State));
	FString CopiedContents;
	FPlatformApplicationMisc::ClipboardPaste(CopiedContents);
	TestEqual(TEXT("Only six digits are copied"), CopiedContents, FString(TEXT("123456")));
	TestFalse(TEXT("Copy feedback is shown"), Model->Presentation.CopyFeedback.IsEmpty());
	Model->Refresh(State, nullptr, true, true);
	TestFalse(TEXT("Refresh keeps copy feedback"), Model->Presentation.CopyFeedback.IsEmpty());
	Model->ClearCopyFeedback();
	TestTrue(TEXT("Clearing removes copy feedback"), Model->Presentation.CopyFeedback.IsEmpty());

	World->DestroyWorld(false);
	return true;
}

#endif
