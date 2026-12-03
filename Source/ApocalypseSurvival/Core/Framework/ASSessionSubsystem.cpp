#include "Core/Framework/ASSessionSubsystem.h"
#include "Core/Framework/ASLobbyPlayerController.h"
#include "Core/Framework/ASPrivateLobbyGameMode.h"
#include "Core/Loading/ASLoadingFlowSubsystem.h"
#include "Core/Settings/ASFrontendSettings.h"

#include "Engine/LocalPlayer.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Online/OnlineSessionNames.h"
#include "OnlineSubsystem.h"
#include "OnlineSessionSettings.h"
#include "OnlineSubsystemUtils.h"
#include "Interfaces/OnlineExternalUIInterface.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Core/UI/ASSessionInviteWidget.h"
#include "Characters/Player/Data/ASCharacterDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "GameMapsSettings.h"
#include "TimerManager.h"
#include "Core/UI/ASLoadingScreenSubsystem.h"

namespace
{
	const FName RoomNameKey(TEXT("RoomName"));
	const FName RoomCodeKey(TEXT("RoomCode"));
	const FName RequiresPasswordKey(TEXT("RequiresPassword"));
	const FName GameIdKey(TEXT("ASGame"));
	const FName LobbyOpenKey(TEXT("LobbyOpen"));
	const FName LobbyPlayerCountKey(TEXT("LobbyPlayerCount"));
	// Also isolates our lobbies from other projects using the shared test App ID 480.
	constexpr int32 GameProtocolId = 0x41535001;
}

void UASSessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (GEngine)
	{
		GEngine->OnNetworkFailure().AddUObject(this, &ThisClass::HandleNetworkFailure);
		GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
	}
	FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandleMapLoaded);
	FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &ThisClass::HandleWorldPostActorTick);

	IOnlineSubsystem* OnlineSubsystem = Online::GetSubsystem(GetWorld());
	SessionInterface = OnlineSubsystem ? OnlineSubsystem->GetSessionInterface() : nullptr;
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnSessionUserInviteAcceptedDelegates.AddUObject(this, &ThisClass::HandleSessionInviteAccepted);
	}
	UE_LOG(LogTemp, Log, TEXT("[Session] Backend=%s: %s"),
		OnlineSubsystem ? *OnlineSubsystem->GetSubsystemName().ToString() : TEXT("None"), *GetConnectionStatusText().ToString());

	if (!SessionInterface.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Session] Online session interface를 찾지 못했습니다."));
	}
}

void UASSessionSubsystem::Deinitialize()
{
	GetGameInstance()->GetTimerManager().ClearTimer(JoinTimeoutTimer);
	GetGameInstance()->GetTimerManager().ClearTimer(DestroyTimeoutTimer);
	GetGameInstance()->GetTimerManager().ClearTimer(ReturnToMenuTimer);
	FWorldDelegates::OnWorldPostActorTick.RemoveAll(this);
	if (GEngine)
	{
		GEngine->OnNetworkFailure().RemoveAll(this);
		GEngine->OnTravelFailure().RemoveAll(this);
	}
	FCoreUObjectDelegates::PostLoadMapWithWorld.RemoveAll(this);
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnSessionUserInviteAcceptedDelegates.RemoveAll(this);
		SessionInterface->OnCreateSessionCompleteDelegates.RemoveAll(this);
		SessionInterface->OnFindSessionsCompleteDelegates.RemoveAll(this);
		SessionInterface->OnJoinSessionCompleteDelegates.RemoveAll(this);
		SessionInterface->OnDestroySessionCompleteDelegates.RemoveAll(this);
	}

	SessionSearch.Reset();
	DismissSessionInvite();
	SessionInterface.Reset();

	Super::Deinitialize();
}

FUniqueNetIdRepl UASSessionSubsystem::GetLocalUserId() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const ULocalPlayer* LocalPlayer = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetPreferredUniqueNetId() : FUniqueNetIdRepl();
}

bool UASSessionSubsystem::IsSteamSession() const
{
	const IOnlineSubsystem* Subsystem = Online::GetSubsystem(GetWorld());
	return Subsystem && Subsystem->GetSubsystemName() == FName(TEXT("STEAM"));
}

bool UASSessionSubsystem::IsSessionServiceReady() const
{
	if (!SessionInterface.IsValid()) return false;
	if (!IsSteamSession()) return (GetWorld() && GetWorld()->WorldType == EWorldType::PIE)
		|| FParse::Param(FCommandLine::Get(), TEXT("nosteam"));
	const IOnlineIdentityPtr Identity = Online::GetSubsystem(GetWorld())->GetIdentityInterface();
	return Identity.IsValid() && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn;
}

FText UASSessionSubsystem::GetConnectionStatusText() const
{
	if (!IsSessionServiceReady())
		return NSLOCTEXT("Matchmaking", "Offline", "온라인 서비스에 연결할 수 없습니다. Steam에 로그인한 뒤 게임을 다시 실행해 주세요.");
	return IsSteamSession()
		? NSLOCTEXT("Matchmaking", "OnlineLobbyHint", "공개 로비에 참가하거나 새 로비를 만들어 친구를 초대할 수 있습니다.")
		: NSLOCTEXT("Matchmaking", "LocalLobbyHint", "Steam에 연결되어 있지 않습니다. 같은 네트워크의 로비만 이용할 수 있습니다.");
}

FOnlineSessionSettings UASSessionSubsystem::MakeSessionSettings(const bool bSteam, const int32 PublicConnections,
	const FString& RoomName, const FString& RoomCode, const bool bRequiresPassword)
{
	FOnlineSessionSettings Settings;
	Settings.NumPublicConnections = FMath::Clamp(PublicConnections, 2, MaxRoomPlayers);
	Settings.bIsLANMatch = !bSteam;
	Settings.bIsDedicated = false;
	Settings.bShouldAdvertise = true;
	Settings.bAllowJoinInProgress = true;
	Settings.bAllowInvites = bSteam;
	Settings.bAllowJoinViaPresence = bSteam;
	Settings.bUsesPresence = bSteam;
	Settings.bUseLobbiesIfAvailable = bSteam;
	Settings.Set(RoomNameKey, RoomName, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(RoomCodeKey, RoomCode, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(RequiresPasswordKey, bRequiresPassword, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(GameIdKey, GameProtocolId, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(LobbyOpenKey, true, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(LobbyPlayerCountKey, 1, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	return Settings;
}

int32 UASSessionSubsystem::ReadLobbyPlayerCount(const FOnlineSession& Session)
{
	const int32 Capacity = Session.SessionSettings.NumPublicConnections;
	if (Capacity <= 0) return 0;
	int32 Count = 0;
	if (!Session.SessionSettings.Get(LobbyPlayerCountKey, Count))
	{
		Count = Capacity - Session.NumOpenPublicConnections;
	}
	// A listed listen-server room always includes its host.
	return FMath::Clamp(Count, 1, Capacity);
}

void UASSessionSubsystem::ConfigureSearch(FOnlineSessionSearch& Search, const bool bSteam, const int32 MaxResults)
{
	Search.bIsLanQuery = !bSteam;
	Search.MaxSearchResults = FMath::Clamp(MaxResults, 1, 1000);
	if (bSteam)
	{
		Search.QuerySettings.Set(SEARCH_LOBBIES, true, EOnlineComparisonOp::Equals);
		Search.QuerySettings.Set(GameIdKey, GameProtocolId, EOnlineComparisonOp::Equals);
	}
}

bool UASSessionSubsystem::IsCompatibleSession(const FOnlineSessionSearchResult& Result)
{
	int32 Protocol = 0;
	bool bOpen = false;
	return Result.IsValid() && Result.Session.SessionSettings.Get(GameIdKey, Protocol) && Protocol == GameProtocolId
		&& Result.Session.SessionSettings.Get(LobbyOpenKey, bOpen) && bOpen;
}

bool UASSessionSubsystem::CanInviteFriends() const
{
	if (!IsSteamSession() || !IsSessionServiceReady() || bLeavingRoom || bDestroyingSession || bJoiningSession) return false;
	const FNamedOnlineSession* Session = SessionInterface->GetNamedSession(NAME_GameSession);
	return Session && Session->SessionInfo.IsValid() && Session->SessionSettings.bAllowInvites
		&& Session->SessionSettings.bAllowJoinInProgress && Session->NumOpenPublicConnections > 0
		&& GetWorld() && GetWorld()->GetNetMode() != NM_Standalone;
}

bool UASSessionSubsystem::ShowInviteFriendsUI()
{
	if (!CanInviteFriends()) return false;
	const IOnlineExternalUIPtr ExternalUI = Online::GetSubsystem(GetWorld())->GetExternalUIInterface();
	return ExternalUI.IsValid() && ExternalUI->ShowInviteUI(0, NAME_GameSession);
}

void UASSessionSubsystem::HandleSessionInviteAccepted(const bool bWasSuccessful, const int32 ControllerId,
	FUniqueNetIdPtr UserId, const FOnlineSessionSearchResult& InviteResult)
{
	const FUniqueNetIdRepl LocalId = GetLocalUserId();
	if (!bWasSuccessful || !UserId.IsValid() || (LocalId.IsValid() && *LocalId != *UserId)
		|| !IsSteamSession() || !IsCompatibleSession(InviteResult))
	{
		ReturnToMenuMessage = FText::FromString(TEXT("초대한 방을 찾지 못했습니다. 같은 버전의 게임인지 확인하고 다시 초대해 주세요."));
		OnSessionJoined.Broadcast(false, ReturnToMenuMessage.ToString());
		return;
	}
	const FNamedOnlineSession* Current = SessionInterface->GetNamedSession(NAME_GameSession);
	if (Current && Current->SessionInfo.IsValid() && Current->GetSessionIdStr() == InviteResult.GetSessionIdStr()) return;
	DismissSessionInvite();
	PendingInvite = InviteResult;
	// World tick waits for in-flight operations and startup travel before switching rooms.
}

void UASSessionSubsystem::ProcessPendingInvite(UWorld* World)
{
	if (!PendingInvite.IsSet() || bLeavingRoom || bDestroyingSession || bCreatingSession || bJoiningSession || bFindingSessions
		|| !World->GetFirstPlayerController()) return;
	if (SessionInterface.IsValid() && (SessionInterface->GetNamedSession(NAME_GameSession) || World->GetNetMode() != NM_Standalone))
	{
		ReturnToMenuWithError(FText::FromString(TEXT("친구 초대를 수락하여 기존 방에서 나왔습니다.")));
		return;
	}
	if (bInviteAccepted)
	{
		const FOnlineSessionSearchResult Result = PendingInvite.GetValue();
		const FString Password = AcceptedInvitePassword;
		DismissSessionInvite();
		JoinSessionResult(Result, Password);
		return;
	}
	if (InviteWidget && InviteWidget->IsInViewport()) return;
	InviteWidget = CreateWidget<UASSessionInviteWidget>(World->GetFirstPlayerController());
	if (!InviteWidget) return;
	FString RoomName = PendingInvite->Session.OwningUserName;
	bool bPassword = false;
	PendingInvite->Session.SessionSettings.Get(RoomNameKey, RoomName);
	PendingInvite->Session.SessionSettings.Get(RequiresPasswordKey, bPassword);
	InviteWidget->Configure(RoomName, bPassword);
	InviteWidget->AddToViewport(300);
	InviteWidget->SetKeyboardFocus();
}

bool UASSessionSubsystem::AcceptSessionInvite(const FString& Password)
{
	if (!PendingInvite.IsSet()) return false;
	bool bPassword = false;
	PendingInvite->Session.SessionSettings.Get(RequiresPasswordKey, bPassword);
	if (bPassword && !IsValidRoomPassword(Password)) return false;
	AcceptedInvitePassword = bPassword ? Password : FString();
	bInviteAccepted = true;
	return true;
}

void UASSessionSubsystem::DismissSessionInvite()
{
	PendingInvite.Reset();
	AcceptedInvitePassword.Reset();
	bInviteAccepted = false;
	if (InviteWidget) InviteWidget->RemoveFromParent();
	InviteWidget = nullptr;
}

bool UASSessionSubsystem::IsValidRoomPassword(const FString& Password)
{
	if (Password.Len() != 4) return false;
	for (const TCHAR Character : Password)
	{
		if (Character < TEXT('0') || Character > TEXT('9')) return false;
	}
	return true;
}

bool UASSessionSubsystem::ValidateRoomPassword(const FString& Password) const
{
	return HostPassword.IsEmpty() || (IsValidRoomPassword(Password) && Password == HostPassword);
}

void UASSessionSubsystem::CreateSession(const int32 PublicConnections, const FString& RoomName, const bool bUsePassword, const FString& Password)
{
	if (bLeavingRoom || bDestroyingSession || bJoiningSession || bCreatingSession || bFindingSessions)
	{
		OnSessionCreated.Broadcast(false);
		return;
	}
	if (bUsePassword && !IsValidRoomPassword(Password))
	{
		OnSessionCreated.Broadcast(false);
		return;
	}
	if (!IsSessionServiceReady())
	{
		OnSessionCreated.Broadcast(false);
		return;
	}

	if (SessionInterface->GetNamedSession(NAME_GameSession) != nullptr)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Session] 이미 GameSession이 존재합니다."));
		OnSessionCreated.Broadcast(false);
		return;
	}

	const FUniqueNetIdRepl UserId = GetLocalUserId();
	if (!UserId.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[Session] 로컬 사용자 ID를 찾지 못했습니다."));
		OnSessionCreated.Broadcast(false);
		return;
	}

	// Independent entropy per host, including when processes start with the same random seed.
	HostedRoomCode = FString::Printf(TEXT("%06u"), FGuid::NewGuid().A % 1000000u);
	HostedLobbyPlayerCount = 1;
	bHostedLobbyOpen = true;
	const FOnlineSessionSettings SessionSettings = MakeSessionSettings(IsSteamSession(), PublicConnections, RoomName, HostedRoomCode, bUsePassword);
	HostPassword = bUsePassword ? Password : FString();
	ReturnToMenuMessage = FText::GetEmpty();
	ClearMatchCharacters();

	SessionInterface->OnCreateSessionCompleteDelegates.RemoveAll(this);
	SessionInterface->OnCreateSessionCompleteDelegates.AddUObject(
		this,
		&ThisClass::HandleCreateSessionComplete);

	bCreatingSession = true;
	if (!SessionInterface->CreateSession(*UserId, NAME_GameSession, SessionSettings))
	{
		SessionInterface->OnCreateSessionCompleteDelegates.RemoveAll(this);
		bCreatingSession = false;
		HostedRoomCode.Reset();
		OnSessionCreated.Broadcast(false);
	}
}

void UASSessionSubsystem::FindSessions(const int32 MaxResults)
{
	if (!IsSessionServiceReady() || bLeavingRoom || bDestroyingSession || bJoiningSession || bCreatingSession || bFindingSessions)
	{
		OnSessionsFound.Broadcast(false, TArray<FASSessionSearchResult>());
		return;
	}

	const FUniqueNetIdRepl UserId = GetLocalUserId();
	if (!UserId.IsValid())
	{
		OnSessionsFound.Broadcast(false, TArray<FASSessionSearchResult>());
		return;
	}

	StartSessionSearch(UserId, MaxResults);
}

void UASSessionSubsystem::StartSessionSearch(const FUniqueNetIdRepl& UserId, const int32 MaxResults)
{
	SessionSearch = MakeShared<FOnlineSessionSearch>();
	ConfigureSearch(*SessionSearch, IsSteamSession(), MaxResults);
	if (IsSteamSession() && !PendingRoomCode.IsEmpty())
	{
		SessionSearch->QuerySettings.Set(RoomCodeKey, PendingRoomCode, EOnlineComparisonOp::Equals);
	}

	SessionInterface->OnFindSessionsCompleteDelegates.RemoveAll(this);
	SessionInterface->OnFindSessionsCompleteDelegates.AddUObject(
		this,
		&ThisClass::HandleFindSessionsComplete);

	bFindingSessions = true;
	if (!SessionInterface->FindSessions(*UserId, SessionSearch.ToSharedRef()))
	{
		SessionInterface->OnFindSessionsCompleteDelegates.RemoveAll(this);
		SessionSearch.Reset();
		HandleFindSessionsComplete(false);
	}
}

void UASSessionSubsystem::JoinSessionByIndex(const int32 ResultIndex, const FString& Password)
{
	if (!SessionSearch.IsValid() || !SessionSearch->SearchResults.IsValidIndex(ResultIndex))
	{
		OnSessionJoined.Broadcast(false, TEXT("참가할 세션을 찾지 못했습니다. 방을 다시 검색해 주세요."));
		return;
	}
	JoinSessionResult(SessionSearch->SearchResults[ResultIndex], Password);
}

void UASSessionSubsystem::JoinSessionByRoomCode(const FString& RoomCode, const FString& Password)
{
	const FString Code = RoomCode.TrimStartAndEnd();
	if (!IsValidRoomCode(Code))
	{
		OnSessionJoined.Broadcast(false, TEXT("방 코드는 숫자 6자리로 입력해 주세요."));
		return;
	}
	if (!Password.IsEmpty() && !IsValidRoomPassword(Password))
	{
		OnSessionJoined.Broadcast(false, TEXT("비밀번호는 숫자 4자리로 입력해 주세요."));
		return;
	}
	if (bLeavingRoom || bDestroyingSession || bJoiningSession || bCreatingSession || bFindingSessions)
	{
		OnSessionJoined.Broadcast(false, TEXT("이전 요청을 처리 중입니다. 잠시 후 다시 시도해 주세요."));
		return;
	}
	if (!IsSessionServiceReady())
	{
		OnSessionJoined.Broadcast(false, GetConnectionStatusText().ToString());
		return;
	}
	const FUniqueNetIdRepl UserId = GetLocalUserId();
	if (!UserId.IsValid() || SessionInterface->GetNamedSession(NAME_GameSession))
	{
		OnSessionJoined.Broadcast(false, TEXT("이미 방에 참가했거나 플레이어 정보를 확인할 수 없습니다."));
		return;
	}
	PendingRoomCode = Code;
	PendingRoomCodePassword = Password;
	GetGameInstance()->GetTimerManager().SetTimer(JoinTimeoutTimer, this, &ThisClass::HandleJoinTimeout, 30.0f, false);
	if (UASLoadingScreenSubsystem* Loading = GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>())
	{
		Loading->ShowLoadingScreen(FSimpleDelegate::CreateUObject(this, &ThisClass::CancelJoin));
	}
	StartSessionSearch(UserId, 1000);
}

bool UASSessionSubsystem::IsValidRoomCode(const FString& RoomCode)
{
	if (RoomCode.Len() != 6) return false;
	for (const TCHAR Character : RoomCode)
	{
		if (Character < TEXT('0') || Character > TEXT('9')) return false;
	}
	return true;
}

void UASSessionSubsystem::JoinSessionResult(const FOnlineSessionSearchResult& SearchResult, const FString& Password)
{
	if (bLeavingRoom || bDestroyingSession || bJoiningSession || bCreatingSession || bFindingSessions)
	{
		OnSessionJoined.Broadcast(false, TEXT("이전 세션 요청을 처리 중입니다. 잠시 후 다시 시도해 주세요."));
		return;
	}
	if (SessionInterface.IsValid() && SessionInterface->GetNamedSession(NAME_GameSession))
	{
		OnSessionJoined.Broadcast(false, TEXT("이미 세션에 참가해 있습니다."));
		return;
	}
	if (!IsSessionServiceReady() || !IsCompatibleSession(SearchResult))
	{
		OnSessionJoined.Broadcast(false, TEXT("참가할 세션을 찾지 못했습니다."));
		return;
	}

	const FUniqueNetIdRepl UserId = GetLocalUserId();
	if (!UserId.IsValid())
	{
		OnSessionJoined.Broadcast(false, TEXT("로컬 사용자 ID를 찾지 못했습니다."));
		return;
	}

	bool bRequiresPassword = false;
	SearchResult.Session.SessionSettings.Get(RequiresPasswordKey, bRequiresPassword);
	if (bRequiresPassword && !IsValidRoomPassword(Password))
	{
		OnSessionJoined.Broadcast(false, TEXT("비밀번호는 숫자 4자리로 입력해 주세요."));
		return;
	}
	PendingJoinPassword = bRequiresPassword ? Password : FString();
	SessionInterface->OnJoinSessionCompleteDelegates.RemoveAll(this);
	SessionInterface->OnJoinSessionCompleteDelegates.AddUObject(
		this,
		&ThisClass::HandleJoinSessionComplete);

	bJoiningSession = true;
	GetGameInstance()->GetTimerManager().SetTimer(JoinTimeoutTimer, this, &ThisClass::HandleJoinTimeout, 30.0f, false);
	GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()->ShowLoadingScreen(FSimpleDelegate::CreateUObject(this, &ThisClass::CancelJoin));
	if (!SessionInterface->JoinSession(
		*UserId,
		NAME_GameSession,
		SearchResult))
	{
		StopJoinAttempt();
		DestroySession();
		OnSessionJoined.Broadcast(false, TEXT("세션 참가 요청을 시작하지 못했습니다."));
	}
}

void UASSessionSubsystem::DestroySession()
{
	if (bDestroyingSession) return;
	bDestroyingSession = true;
	if (!SessionInterface.IsValid())
	{
		HandleDestroySessionComplete(NAME_GameSession, false);
		return;
	}
	if (!SessionInterface->GetNamedSession(NAME_GameSession))
	{
		HandleDestroySessionComplete(NAME_GameSession, true);
		return;
	}
	SessionInterface->OnDestroySessionCompleteDelegates.RemoveAll(this);
	SessionInterface->OnDestroySessionCompleteDelegates.AddUObject(this, &ThisClass::HandleDestroySessionComplete);
	GetGameInstance()->GetTimerManager().SetTimer(DestroyTimeoutTimer, this, &ThisClass::HandleDestroyTimeout, 5.0f, false);
	if (!SessionInterface->DestroySession(NAME_GameSession)) HandleDestroySessionComplete(NAME_GameSession, false);
}

void UASSessionSubsystem::StopJoinAttempt()
{
	bJoiningSession = false;
	bJoinTravelPending = false;
	PendingJoinPassword.Reset();
	PendingRoomCode.Reset();
	PendingRoomCodePassword.Reset();
	GetGameInstance()->GetTimerManager().ClearTimer(JoinTimeoutTimer);
	if (SessionInterface.IsValid()) SessionInterface->OnJoinSessionCompleteDelegates.RemoveAll(this);
	const auto* Flow = GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>();
	// The loading level owns its preparation screen until that world is left.
	if (!Flow || (!Flow->IsLoading() && Flow->GetStatus().Phase != EASLoadingPhase::Failed))
		GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()->HideLoadingScreen();
}

void UASSessionSubsystem::LeaveRoom()
{
	ReturnToMenuWithError(FText::GetEmpty());
}

void UASSessionSubsystem::LeaveRoomForPrivateLobby()
{
	BeginLeavingRoom(FText::GetEmpty(), true);
}

void UASSessionSubsystem::LeaveRoomForMatchmaking()
{
	if (bLeavingRoom || !GetWorld()) return;
	bReopenMatchmaking = true;
	LeaveRoomForPrivateLobby();
}

void UASSessionSubsystem::CancelJoin()
{
	if (bJoiningSession || !PendingRoomCode.IsEmpty()) ReturnToMenuWithError(FText::FromString(TEXT("방 참가를 취소했습니다.")));
}

void UASSessionSubsystem::HandleJoinTimeout()
{
	if (bJoiningSession || !PendingRoomCode.IsEmpty())
		BeginLeavingRoom(FText::FromString(TEXT("30초 안에 서버에 연결하지 못했습니다. 다시 검색하여 참가해 주세요.")), true);
}

void UASSessionSubsystem::HandleDestroyTimeout()
{
	UE_LOG(LogTemp, Warning, TEXT("[Session] Session cleanup timed out; removing the local session."));
	HandleDestroySessionComplete(NAME_GameSession, false);
}

void UASSessionSubsystem::ReturnToMenuWithError(const FText& Message)
{
	BeginLeavingRoom(Message, false);
}

void UASSessionSubsystem::BeginLeavingRoom(const FText& Message, bool bToPrivateLobby)
{
	if (bLeavingRoom || !GetWorld()) return;
	bLeavingRoom = true;
	bReturnToPrivateLobby = bToPrivateLobby;
	ReturnToMenuMessage = Message;
	if (auto* Flow = GetGameInstance()->GetSubsystem<UASLoadingFlowSubsystem>()) Flow->CancelLoading();
	const bool bWasJoining = bJoiningSession;
	StopJoinAttempt();
	if ((bWasJoining || bToPrivateLobby) && GEngine)
	{
		// Drop any queued join or default-map travel before waiting for session cleanup.
		GEngine->SetClientTravel(GetWorld(), TEXT(""), TRAVEL_Absolute);
	}
	if (bWasJoining && GEngine)
	{
		// The engine looks up the pending driver while dispatching a network failure.
		GetGameInstance()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (UWorld* World = GetWorld(); bLeavingRoom && World && GEngine) GEngine->CancelPending(World);
		}));
	}
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnCreateSessionCompleteDelegates.RemoveAll(this);
		SessionInterface->OnFindSessionsCompleteDelegates.RemoveAll(this);
		if (bFindingSessions) SessionInterface->CancelFindSessions();
	}
	bCreatingSession = false;
	bFindingSessions = false;
	if (GetWorld()->GetNetMode() == NM_ListenServer) SetLobbyOpen(false);
	DestroySession();
}

void UASSessionSubsystem::FinishLeavingRoom()
{
	if (!bLeavingRoom) return;
	ClearMatchCharacters();
	SessionSearch.Reset();
	HostPassword.Reset();
	PendingJoinPassword.Reset();
	if (GetGameInstance()->GetTimerManager().TimerExists(ReturnToMenuTimer)) return;
	// Leave the current engine/network callback before changing worlds.
	ReturnToMenuTimer = GetGameInstance()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		FString Destination = UGameMapsSettings::GetGameDefaultMap();
		if (bReturnToPrivateLobby)
		{
			const FString LobbyMap = GetDefault<UASFrontendSettings>()->PrivateLobbyMap.ToSoftObjectPath().GetLongPackageName();
			if (!LobbyMap.IsEmpty() && FPackageName::DoesPackageExist(LobbyMap)) Destination = LobbyMap;
			else UE_LOG(LogTemp, Warning, TEXT("[Session] The configured private lobby map is unavailable: %s"), *LobbyMap);

			if (UWorld* World = GetWorld(); World && GEngine)
			{
				World->NextURL.Reset();
				GEngine->CancelPending(World);
			}
		}
		UGameplayStatics::OpenLevel(GetGameInstance(), FName(*Destination), true);
	}));
}

bool UASSessionSubsystem::HostTravelToMap(const FString& MapPath)
{
	UWorld* World = GetWorld();
	if (!World || !World->GetAuthGameMode() || MapPath.IsEmpty())
	{
		return false;
	}

	FString TravelURL = MapPath;
	if (!TravelURL.Contains(TEXT("?")))
	{
		TravelURL += TEXT("?listen");
	}
	else if (!TravelURL.Contains(TEXT("listen")))
	{
		TravelURL += TEXT("?listen");
	}

	return World->ServerTravel(TravelURL);
}

bool UASSessionSubsystem::HasActiveRoom() const
{
	return SessionInterface.IsValid() && SessionInterface->GetNamedSession(NAME_GameSession) != nullptr;
}

bool UASSessionSubsystem::HostCurrentLobby()
{
	UWorld* World = GetWorld();
	if (!World || !World->GetAuthGameMode<AASPrivateLobbyGameMode>() || !HasActiveRoom()) return false;
	if (World->GetNetMode() == NM_ListenServer) return true;
	if (World->GetNetMode() != NM_Standalone) return false;
	FURL ListenURL = World->URL;
	ListenURL.AddOption(TEXT("listen"));
	const bool bListening = World->Listen(ListenURL);
	if (bListening)
	{
		auto* Mode = World->GetAuthGameMode<AASPrivateLobbyGameMode>();
		Mode->RefreshPawnVisibility();
		Mode->RefreshLobby();
	}
	return bListening;
}

void UASSessionSubsystem::SetLobbyOpen(const bool bOpen)
{
	bHostedLobbyOpen = bOpen;
	UpdateLobbyAdvertisement();
}

void UASSessionSubsystem::SetLobbyPlayerCount(int32 PlayerCount)
{
	if (HostedRoomCode.IsEmpty() || bCreatingSession || bDestroyingSession || bLeavingRoom) return;
	PlayerCount = FMath::Clamp(PlayerCount, 1, MaxRoomPlayers);
	if (HostedLobbyPlayerCount == PlayerCount) return;
	const int32 PriorCount = HostedLobbyPlayerCount;
	HostedLobbyPlayerCount = PlayerCount;
	if (!UpdateLobbyAdvertisement()) HostedLobbyPlayerCount = PriorCount;
}

bool UASSessionSubsystem::UpdateLobbyAdvertisement()
{
	if (!SessionInterface.IsValid() || HostedRoomCode.IsEmpty()) return false;
	const FOnlineSessionSettings* CurrentSettings = SessionInterface->GetSessionSettings(NAME_GameSession);
	if (!CurrentSettings) return false;
	FOnlineSessionSettings Settings = *CurrentSettings;
	Settings.bShouldAdvertise = bHostedLobbyOpen;
	Settings.bAllowJoinInProgress = bHostedLobbyOpen;
	Settings.bAllowInvites = bHostedLobbyOpen && IsSteamSession();
	Settings.bAllowJoinViaPresence = Settings.bAllowInvites;
	Settings.Set(LobbyOpenKey, bHostedLobbyOpen, EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	Settings.Set(LobbyPlayerCountKey, FMath::Min(HostedLobbyPlayerCount, Settings.NumPublicConnections),
		EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	if (SessionInterface->UpdateSession(NAME_GameSession, Settings)) return true;
	UE_LOG(LogTemp, Warning, TEXT("[Session] Failed to update lobby advertisement."));
	return false;
}

void UASSessionSubsystem::SaveMatchCharacter(const FUniqueNetIdRepl& PlayerId, const UASCharacterDefinition* Definition)
{
	if (PlayerId.IsValid() && Definition) MatchCharacters.Add(PlayerId.ToString(), Definition);
}

const UASCharacterDefinition* UASSessionSubsystem::FindMatchCharacter(const FUniqueNetIdRepl& PlayerId) const
{
	const TObjectPtr<const UASCharacterDefinition>* Definition = PlayerId.IsValid() ? MatchCharacters.Find(PlayerId.ToString()) : nullptr;
	return Definition ? Definition->Get() : nullptr;
}

void UASSessionSubsystem::ClearMatchCharacters()
{
	MatchCharacters.Reset();
}

void UASSessionSubsystem::HandleCreateSessionComplete(
	const FName SessionName,
	const bool bWasSuccessful)
{
	if (!bCreatingSession || bLeavingRoom) return;
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnCreateSessionCompleteDelegates.RemoveAll(this);
	}

	bCreatingSession = false;
	bool bRoomReady = bWasSuccessful;
	// Room creation must finish even when its window was closed during the online request.
	if (bRoomReady && AASPrivateLobbyGameMode::IsPrivateLobby(GetWorld()) && !HostCurrentLobby())
	{
		bRoomReady = false;
		DestroySession();
	}
	if (!bRoomReady) HostedRoomCode.Reset();
	UE_LOG(LogTemp, Log, TEXT("[Session] 세션 생성: %s"), bRoomReady ? TEXT("성공") : TEXT("실패"));
	OnSessionCreated.Broadcast(bRoomReady);
}

void UASSessionSubsystem::HandleFindSessionsComplete(const bool bWasSuccessful)
{
	if (!bFindingSessions || bLeavingRoom) return;
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnFindSessionsCompleteDelegates.RemoveAll(this);
	}

	bFindingSessions = false;
	TArray<FASSessionSearchResult> Results;
	if (bWasSuccessful && SessionSearch.IsValid())
	{
		for (int32 Index = 0; Index < SessionSearch->SearchResults.Num(); ++Index)
		{
			const FOnlineSessionSearchResult& SearchResult = SessionSearch->SearchResults[Index];
			if (!IsCompatibleSession(SearchResult)) continue;
			FASSessionSearchResult Result;
			Result.Index = Index;
			Result.RoomName = SearchResult.Session.OwningUserName;
			SearchResult.Session.SessionSettings.Get(RoomNameKey, Result.RoomName);
			SearchResult.Session.SessionSettings.Get(RoomCodeKey, Result.RoomCode);
			Result.MaxPlayers = SearchResult.Session.SessionSettings.NumPublicConnections;
			SearchResult.Session.SessionSettings.Get(RequiresPasswordKey, Result.bRequiresPassword);
			Result.CurrentPlayers = ReadLobbyPlayerCount(SearchResult.Session);
			Results.Add(Result);
		}
	}
	if (!PendingRoomCode.IsEmpty())
	{
		GetGameInstance()->GetTimerManager().ClearTimer(JoinTimeoutTimer);
		if (UASLoadingScreenSubsystem* Loading = GetGameInstance()->GetSubsystem<UASLoadingScreenSubsystem>()) Loading->HideLoadingScreen();
		const FString RequestedCode = PendingRoomCode;
		const FString Password = PendingRoomCodePassword;
		PendingRoomCode.Reset();
		PendingRoomCodePassword.Reset();
		TArray<FOnlineSessionSearchResult> Matches;
		if (bWasSuccessful && SessionSearch.IsValid())
		{
			Matches = SessionSearch->SearchResults.FilterByPredicate([&RequestedCode](const FOnlineSessionSearchResult& Candidate)
			{
				FString CandidateCode;
				return IsCompatibleSession(Candidate) && Candidate.Session.SessionSettings.Get(RoomCodeKey, CandidateCode)
					&& CandidateCode == RequestedCode;
			});
		}
		if (Matches.Num() == 1 && Matches[0].Session.NumOpenPublicConnections > 0) JoinSessionResult(Matches[0], Password);
		else OnSessionJoined.Broadcast(false, !bWasSuccessful ? TEXT("방 코드 검색에 실패했습니다. 연결 상태를 확인한 후 다시 시도해 주세요.")
			: Matches.Num() > 1 ? TEXT("같은 코드의 방이 여러 개입니다. 방 목록을 이용하거나 방장에게 재생성을 요청해 주세요.")
			: Matches.Num() == 1 ? TEXT("방이 가득 찼습니다.") : TEXT("해당 코드의 열린 방을 찾을 수 없습니다. 코드를 확인해 주세요."));
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("[Session] 세션 검색: %d개"), Results.Num());
	OnSessionsFound.Broadcast(bWasSuccessful, Results);
}

void UASSessionSubsystem::HandleJoinSessionComplete(
	const FName SessionName,
	const EOnJoinSessionCompleteResult::Type Result)
{
	if (!bJoiningSession || bLeavingRoom) return;
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnJoinSessionCompleteDelegates.RemoveAll(this);
	}

	if (Result != EOnJoinSessionCompleteResult::Success || !SessionInterface.IsValid())
	{
		StopJoinAttempt();
		DestroySession();
		OnSessionJoined.Broadcast(false, TEXT("세션 참가에 실패했습니다."));
		return;
	}

	FString ConnectString;
	if (!SessionInterface->GetResolvedConnectString(NAME_GameSession, ConnectString))
	{
		StopJoinAttempt();
		DestroySession();
		OnSessionJoined.Broadcast(false, TEXT("호스트 주소를 확인하지 못했습니다."));
		return;
	}

	APlayerController* PlayerController = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PlayerController)
	{
		StopJoinAttempt();
		DestroySession();
		OnSessionJoined.Broadcast(false, TEXT("플레이어 컨트롤러를 찾지 못했습니다."));
		return;
	}

	bJoinTravelPending = true;
	if (!PendingJoinPassword.IsEmpty()) ConnectString += TEXT("?RoomPassword=") + PendingJoinPassword;
	PendingJoinPassword.Reset();
	PlayerController->ClientTravel(ConnectString, TRAVEL_Absolute);
	OnSessionJoined.Broadcast(true, FString());
}

void UASSessionSubsystem::HandleDestroySessionComplete(
	const FName SessionName,
	const bool bWasSuccessful)
{
	if (!bDestroyingSession) return;
	bDestroyingSession = false;
	GetGameInstance()->GetTimerManager().ClearTimer(DestroyTimeoutTimer);
	if (SessionInterface.IsValid())
	{
		SessionInterface->OnDestroySessionCompleteDelegates.RemoveAll(this);
		if (!bWasSuccessful) SessionInterface->RemoveNamedSession(NAME_GameSession);
	}
	HostPassword.Reset();
	HostedRoomCode.Reset();
	UE_LOG(LogTemp, Log, TEXT("[Session] 세션 종료: %s"), bWasSuccessful ? TEXT("성공") : TEXT("실패"));
	OnSessionDestroyed.Broadcast(bWasSuccessful);
	FinishLeavingRoom();
}

bool UASSessionSubsystem::ShouldEndHostSessionForNetworkFailure(const ENetworkFailure::Type FailureType)
{
	return FailureType == ENetworkFailure::NetDriverAlreadyExists || FailureType == ENetworkFailure::NetDriverCreateFailure
		|| FailureType == ENetworkFailure::NetDriverListenFailure;
}

void UASSessionSubsystem::HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error)
{
	if (!World && NetDriver && GEngine)
	{
		// A connection can fail before the net driver has a destination world.
		const FWorldContext* Context = GEngine->GetWorldContextFromPendingNetGameNetDriver(NetDriver);
		if (Context && Context->OwningGameInstance == GetGameInstance()) World = Context->World();
	}
	if (!World || World->GetGameInstance() != GetGameInstance()) return;
	if (NetDriver && NetDriver != World->GetNetDriver() && NetDriver->NetDriverName != FName(TEXT("PendingNetDriver"))
		&& NetDriver->NetDriverName != FName(TEXT("GameNetDriver"))) return;
	// A remote player's connection failure is handled by Logout, not by closing the host's room.
	if (World->GetNetMode() == NM_ListenServer && !ShouldEndHostSessionForNetworkFailure(FailureType)) return;
	HandleConnectionFailure(World, Error.IsEmpty() ? TEXT("서버 연결에 실패했습니다.") : Error);
}

void UASSessionSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error)
{
	if (!World || World->GetGameInstance() != GetGameInstance()) return;
	if (ShouldRecoverToPrivateLobby(*World))
	{
		HandleConnectionFailure(World, Error);
		return;
	}
	UE_LOG(LogTemp, Warning, TEXT("[Session] Travel failed: %s"), *Error);
	ReturnToMenuWithError(FText::FromString(TEXT("맵 이동에 실패하여 메인메뉴로 돌아왔습니다. 다시 방을 생성하거나 참가해 주세요.")));
}

void UASSessionSubsystem::HandleMapLoaded(UWorld* World)
{
	if (World && World->GetGameInstance() == GetGameInstance() && World->GetNetMode() == NM_Standalone)
	{
		bLeavingRoom = false;
		bReturnToPrivateLobby = false;
		const bool bShowBrowser = bReopenMatchmaking;
		bReopenMatchmaking = false;
		if (bShowBrowser && AASPrivateLobbyGameMode::IsPrivateLobby(World))
		{
			if (AASLobbyPlayerController* Player = Cast<AASLobbyPlayerController>(World->GetFirstPlayerController()))
				Player->OpenMatchmaking();
		}
	}
}

void UASSessionSubsystem::HandleWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds)
{
	if (World && World == GetWorld() && World->HasBegunPlay()) ProcessPendingInvite(World);
	if (bJoiningSession && bJoinTravelPending && World && World == GetWorld() && World->GetNetMode() == NM_Client
		&& World->HasBegunPlay() && World->GetFirstPlayerController())
	{
		StopJoinAttempt();
		UE_LOG(LogTemp, Log, TEXT("[Session] Joined world is ready."));
	}
}

void UASSessionSubsystem::HandleConnectionFailure(UWorld* World, const FString& Error)
{
	if (!World || World->GetGameInstance() != GetGameInstance() || bLeavingRoom) return;
	UE_LOG(LogTemp, Warning, TEXT("[Session] %s"), *Error);
	const bool bWasJoining = bJoiningSession;
	const FText Message = FText::FromString(bWasJoining && Error.Contains(TEXT("AS_WRONG_PASSWORD"))
		? TEXT("비밀번호가 일치하지 않습니다. 방을 다시 선택해 주세요.")
		: Error.Contains(TEXT("AS_GAME_IN_PROGRESS")) || Error.Contains(TEXT("Game is starting."))
			? TEXT("이미 시작한 방에는 참가할 수 없습니다. 다른 방을 선택해 주세요.")
			: World->GetNetMode() == NM_ListenServer ? TEXT("서버 오류로 방을 종료했습니다. 다시 방을 생성해 주세요.")
			: TEXT("서버와 연결이 종료되었습니다. 방장이 나갔거나 연결이 끊겼습니다."));
	BeginLeavingRoom(Message, ShouldRecoverToPrivateLobby(*World));
	if (bWasJoining) OnSessionJoined.Broadcast(false, Error);
}

bool UASSessionSubsystem::ShouldRecoverToPrivateLobby(const UWorld& World) const
{
	const ENetMode NetMode = World.GetNetMode();
	// A failed client travel can already have fallen back to a standalone world.
	return bJoiningSession || NetMode == NM_Client
		|| (NetMode == NM_Standalone && HostedRoomCode.IsEmpty() && HasActiveRoom());
}
