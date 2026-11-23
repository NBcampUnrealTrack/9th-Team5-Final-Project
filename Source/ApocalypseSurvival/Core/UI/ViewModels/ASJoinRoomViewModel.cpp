#include "Core/UI/ViewModels/ASJoinRoomViewModel.h"

#include "Algo/AllOf.h"

namespace
{
	bool IsPartialNumericInput(const FString& Input, int32 MaxLength)
	{
		return Input.Len() <= MaxLength && Algo::AllOf(Input, [](TCHAR Character) { return Character >= TEXT('0') && Character <= TEXT('9'); });
	}
}

bool FASJoinRoomPresentation::operator==(const FASJoinRoomPresentation& Other) const
{
	return Status.EqualTo(Other.Status) && RoomCount.EqualTo(Other.RoomCount) && EmptyListMessage.EqualTo(Other.EmptyListMessage)
		&& SelectedRoomName.EqualTo(Other.SelectedRoomName) && SelectedRoomIndex == Other.SelectedRoomIndex
		&& bIdle == Other.bIdle && bCanJoinSelected == Other.bCanJoinSelected && bCanJoinByCode == Other.bCanJoinByCode
		&& bShowPassword == Other.bShowPassword;
}

void UASJoinRoomViewModel::Initialize(UASSessionSubsystem* Sessions, bool bUseRoomList, bool bHasSeparateCodePassword)
{
	Shutdown();
	SessionSubsystem = Sessions;
	bRoomList = bUseRoomList;
	bSeparateCodePassword = bHasSeparateCodePassword;
	Password.Reset();
	if (SessionSubsystem)
	{
		SessionSubsystem->OnSessionsFound.AddUniqueDynamic(this, &ThisClass::HandleSessionsFound);
		SessionSubsystem->OnSessionJoined.AddUniqueDynamic(this, &ThisClass::HandleSessionJoined);
	}
	RefreshRooms();
}

void UASJoinRoomViewModel::Shutdown()
{
	if (!SessionSubsystem) return;
	SessionSubsystem->OnSessionsFound.RemoveDynamic(this, &ThisClass::HandleSessionsFound);
	SessionSubsystem->OnSessionJoined.RemoveDynamic(this, &ThisClass::HandleSessionJoined);
	SessionSubsystem = nullptr;
}

void UASJoinRoomViewModel::SearchRooms()
{
	if (bSearching || bJoining) return;
	if (!SessionSubsystem)
	{
		Status = NSLOCTEXT("Matchmaking", "SearchOffline", "온라인 서비스에 연결할 수 없습니다. 잠시 후 다시 시도해 주세요.");
		Publish();
		return;
	}
	AvailableRooms.Reset();
	bSearching = true;
	bSearchFailed = false;
	Status = bRoomList ? FText::GetEmpty() : NSLOCTEXT("Matchmaking", "Searching", "방 목록을 불러오는 중입니다…");
	RefreshRooms();
	SessionSubsystem->FindSessions();
}

void UASJoinRoomViewModel::HandleSessionsFound(bool bSuccess, const TArray<FASSessionSearchResult>& Results)
{
	if (!bSearching) return;
	bSearching = false;
	bSearchFailed = !bSuccess;
	AvailableRooms = bSuccess ? Results : TArray<FASSessionSearchResult>();
	if (!bRoomList && !AvailableRooms.IsEmpty()) SelectedRoomIndex = AvailableRooms[0].Index;
	if (bSuccess)
		Status = bRoomList ? FText::GetEmpty() : FText::Format(NSLOCTEXT("Matchmaking", "LegacyRoomCount", "검색된 방: {0}개"), AvailableRooms.Num());
	else
		Status = SessionSubsystem && !SessionSubsystem->IsSessionServiceReady() ? SessionSubsystem->GetConnectionStatusText()
			: NSLOCTEXT("Matchmaking", "SearchFailed", "방 목록을 불러오지 못했습니다. 새로고침을 눌러 다시 시도해 주세요.");
	RefreshRooms();
	OnRoomListUpdated.Broadcast(bSuccess);
}

void UASJoinRoomViewModel::JoinRoom(int32 ResultIndex, const FString& EnteredPassword)
{
	if (bSearching || bJoining || !SessionSubsystem) return;
	const FASSessionSearchResult* Room = FindRoom(ResultIndex);
	if (!Room) return;
	if (Room->CurrentPlayers >= Room->MaxPlayers)
	{
		Status = NSLOCTEXT("Matchmaking", "RoomFull", "이 방은 가득 찼습니다. 다른 방을 선택해 주세요.");
		Publish();
		return;
	}
	if (Room->bRequiresPassword && !UASSessionSubsystem::IsValidRoomPassword(EnteredPassword))
	{
		Status = NSLOCTEXT("Matchmaking", "PasswordBeforeJoin", "비밀번호를 숫자 4자리로 입력한 후 참가해 주세요.");
		Publish();
		OnPasswordRequired.Broadcast();
		return;
	}
	bJoining = true;
	Status = NSLOCTEXT("Matchmaking", "Joining", "방 참가 중...");
	Publish();
	SessionSubsystem->JoinSessionByIndex(ResultIndex, EnteredPassword);
}

void UASJoinRoomViewModel::JoinByCode(const FString& EnteredCode, const FString& EnteredPassword)
{
	if (bSearching || bJoining || !SessionSubsystem) return;
	// Finding a room by code replaces the session subsystem's indexed search results.
	AvailableRooms.Reset();
	bJoining = true;
	Status = NSLOCTEXT("Matchmaking", "CheckingRoomCode", "방 코드를 확인하는 중...");
	RefreshRooms();
	SessionSubsystem->JoinSessionByRoomCode(EnteredCode, EnteredPassword);
}

void UASJoinRoomViewModel::HandleSessionJoined(bool bSuccess, const FString& ErrorMessage)
{
	if (!bJoining) return;
	if (!bSuccess) bJoining = false;
	Status = bSuccess ? NSLOCTEXT("Matchmaking", "Connecting", "서버에 연결 중...") : FText::FromString(ErrorMessage);
	Publish();
}

void UASJoinRoomViewModel::FilterRooms(const FString& FilterText)
{
	Filter = FilterText.TrimStartAndEnd();
	RefreshRooms();
}

void UASJoinRoomViewModel::SelectRoom(int32 ResultIndex)
{
	if (SelectedRoomIndex != ResultIndex)
	{
		SelectedRoomIndex = ResultIndex;
		Password.Reset();
	}
	Publish();
}

const FASSessionSearchResult* UASJoinRoomViewModel::FindRoom(int32 ResultIndex) const
{
	return AvailableRooms.FindByPredicate([ResultIndex](const FASSessionSearchResult& Room) { return Room.Index == ResultIndex; });
}

void UASJoinRoomViewModel::SetPassword(const FString& Input)
{
	if (IsPartialNumericInput(Input, 4)) Password = Input;
}

void UASJoinRoomViewModel::SetRoomCode(const FString& Input)
{
	if (!IsPartialNumericInput(Input, 6)) return;
	RoomCode = Input;
	Publish();
}

void UASJoinRoomViewModel::RefreshRooms()
{
	VisibleRoomPositions.Reset();
	bool bSelectionVisible = false;
	for (int32 Position = 0; Position < AvailableRooms.Num(); ++Position)
	{
		const FASSessionSearchResult& Room = AvailableRooms[Position];
		if (!Filter.IsEmpty() && !Room.RoomName.Contains(Filter)) continue;
		VisibleRoomPositions.Add(Position);
		bSelectionVisible |= Room.Index == SelectedRoomIndex;
	}
	if (!bSelectionVisible && SelectedRoomIndex != INDEX_NONE)
	{
		SelectedRoomIndex = INDEX_NONE;
		Password.Reset();
	}
	UE_MVVM_BROADCAST_FIELD_VALUE_CHANGED(VisibleRoomPositions);
	Publish();
}

void UASJoinRoomViewModel::Publish()
{
	FASJoinRoomPresentation Data;
	const FASSessionSearchResult* SelectedRoom = FindRoom(SelectedRoomIndex);
	const bool bRoomHasSpace = SelectedRoom && SelectedRoom->CurrentPlayers < SelectedRoom->MaxPlayers;
	Data.Status = Status;
	Data.bIdle = !bSearching && !bJoining;
	Data.SelectedRoomIndex = SelectedRoomIndex;
	Data.bCanJoinSelected = Data.bIdle && bRoomHasSpace;
	Data.bCanJoinByCode = Data.bIdle && UASSessionSubsystem::IsValidRoomCode(RoomCode);
	Data.bShowPassword = (bRoomHasSpace && SelectedRoom->bRequiresPassword) || (!bSeparateCodePassword && !RoomCode.IsEmpty());
	Data.SelectedRoomName = SelectedRoom ? FText::FromString(SelectedRoom->RoomName)
		: NSLOCTEXT("Matchmaking", "NoRoomSelected", "목록에서 참가할 방을 선택해 주세요.");
	if (!bSearching && !bSearchFailed)
		Data.RoomCount = FText::Format(NSLOCTEXT("Matchmaking", "RoomCount", "{0}개"), VisibleRoomPositions.Num());
	if (bSearching) Data.EmptyListMessage = NSLOCTEXT("Matchmaking", "Searching", "방 목록을 불러오는 중입니다…");
	else if (bSearchFailed) Data.EmptyListMessage = NSLOCTEXT("Matchmaking", "ListUnavailable", "방 목록을 불러올 수 없습니다.");
	else if (!AvailableRooms.IsEmpty()) Data.EmptyListMessage = NSLOCTEXT("Matchmaking", "NoMatches", "검색어와 일치하는 방이 없습니다.");
	else Data.EmptyListMessage = NSLOCTEXT("Matchmaking", "NoRooms", "현재 공개된 방이 없습니다.");
	UE_MVVM_SET_PROPERTY_VALUE(Presentation, Data);
}
