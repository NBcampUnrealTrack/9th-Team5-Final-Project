#include "Core/UI/ViewModels/ASCreateRoomViewModel.h"

#include "Core/Framework/ASSessionSubsystem.h"

void UASCreateRoomViewModel::Initialize(UASSessionSubsystem* Sessions, int32 Capacity, FString Destination,
	bool bHostInPlace, bool bConsumeReturnNotice)
{
	Shutdown();
	SessionSubsystem = Sessions;
	PublicConnections = Capacity;
	LobbyDestination = MoveTemp(Destination);
	bUseCurrentLobby = bHostInPlace;
	FText Notice;
	if (SessionSubsystem)
	{
		SessionSubsystem->OnSessionCreated.AddUniqueDynamic(this, &ThisClass::HandleSessionCreated);
		SessionSubsystem->OnSessionJoined.AddUniqueDynamic(this, &ThisClass::HandleSessionJoined);
		Notice = SessionSubsystem->ReturnToMenuMessage;
		if (Notice.IsEmpty() && !(SessionSubsystem->IsSteamSession() && SessionSubsystem->IsSessionServiceReady()))
			Notice = SessionSubsystem->GetConnectionStatusText();
		if (bConsumeReturnNotice) SessionSubsystem->ReturnToMenuMessage = FText::GetEmpty();
	}
	Publish(Presentation.bIsHosting, Notice);
}

void UASCreateRoomViewModel::Shutdown()
{
	if (!SessionSubsystem) return;
	SessionSubsystem->OnSessionCreated.RemoveDynamic(this, &ThisClass::HandleSessionCreated);
	SessionSubsystem->OnSessionJoined.RemoveDynamic(this, &ThisClass::HandleSessionJoined);
	SessionSubsystem = nullptr;
}

FText UASCreateRoomViewModel::GetInputError(const FString& RoomName, bool bUsePassword, const FString& Password)
{
	if (RoomName.TrimStartAndEnd().IsEmpty())
		return NSLOCTEXT("Matchmaking", "MissingLobbyName", "로비 이름을 입력해 주세요.");
	if (bUsePassword && !UASSessionSubsystem::IsValidRoomPassword(Password))
		return NSLOCTEXT("Matchmaking", "InvalidRoomPassword", "비밀번호는 숫자 4자리로 입력해 주세요.");
	return FText::GetEmpty();
}

void UASCreateRoomViewModel::ValidateRoomForm(const FString& RoomName, bool bUsePassword, const FString& Password)
{
	if (Presentation.bIsHosting) return;
	const FText Error = GetInputError(RoomName, bUsePassword, Password);
	if (!Error.IsEmpty()) FailHosting(Error);
}

void UASCreateRoomViewModel::HostRoom(const FString& RoomName, bool bUsePassword, const FString& Password)
{
	if (Presentation.bIsHosting) return;
	const FText Error = GetInputError(RoomName, bUsePassword, Password);
	if (!Error.IsEmpty())
	{
		FailHosting(Error);
		return;
	}
	if (!SessionSubsystem || (!bUseCurrentLobby && LobbyDestination.IsEmpty()))
	{
		FailHosting(NSLOCTEXT("Matchmaking", "CreateLobbyUnavailable", "지금은 로비를 만들 수 없습니다. 잠시 후 다시 시도해 주세요."));
		return;
	}
	Publish(true, FText::GetEmpty());
	SessionSubsystem->CreateSession(PublicConnections, RoomName.TrimStartAndEnd(), bUsePassword, Password);
}

void UASCreateRoomViewModel::HandleSessionCreated(bool bSuccess)
{
	if (!Presentation.bIsHosting || !SessionSubsystem) return;
	if (!bSuccess)
	{
		FailHosting(!SessionSubsystem->IsSessionServiceReady() ? SessionSubsystem->GetConnectionStatusText()
			: NSLOCTEXT("Matchmaking", "CreateLobbyFailed", "로비를 만들지 못했습니다. 잠시 후 다시 시도해 주세요."));
		return;
	}
	if (bUseCurrentLobby)
	{
		if (SessionSubsystem->HostCurrentLobby()) OnHostedInPlace.Broadcast();
		else
		{
			SessionSubsystem->DestroySession();
			FailHosting(NSLOCTEXT("PrivateLobby", "ListenLobbyFailed", "로비를 열지 못했습니다. 잠시 후 다시 시도해 주세요."));
		}
		return;
	}
	if (!SessionSubsystem->HostTravelToMap(LobbyDestination))
	{
		SessionSubsystem->DestroySession();
		FailHosting(NSLOCTEXT("Matchmaking", "LobbyTravelFailed", "로비 맵 이동 요청에 실패했습니다."));
	}
}

void UASCreateRoomViewModel::HandleSessionJoined(bool bSuccess, const FString& ErrorMessage)
{
	if (!bSuccess) Publish(Presentation.bIsHosting, FText::FromString(ErrorMessage));
}

void UASCreateRoomViewModel::FailHosting(const FText& Message)
{
	Publish(false, Message);
	UE_LOG(LogTemp, Warning, TEXT("[Session] %s"), *Message.ToString());
	OnHostFailed.Broadcast(Message);
}

void UASCreateRoomViewModel::Publish(bool bIsHosting, const FText& Notice)
{
	FASCreateRoomPresentation NewPresentation;
	NewPresentation.bIsHosting = bIsHosting;
	NewPresentation.Notice = Notice;
	NewPresentation.SubmitLabel = bIsHosting ? NSLOCTEXT("Matchmaking", "CreatingLobby", "로비 만드는 중…")
		: NSLOCTEXT("Matchmaking", "CreateLobbyButton", "로비 만들기");
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, NewPresentation);
}
